/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_hook.h>

static void test_hook_entry(void) {
}

MR_TEST(hook, static_init) {
    mr_ptr_t buf[4];
    mr_hook_t hook;

    /* Check static init */
    hook = (mr_hook_t)MR_HOOK_INIT(buf, 4);

    /* Init hook */
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(hook.size, 4);
    MR_TEST_ASSERT_EQ_INT(hook.next, 0);
}

MR_TEST(hook, init) {
    mr_ptr_t buf[4];
    mr_hook_t hook;

    /* Init hook */
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(hook.size, 4);
    MR_TEST_ASSERT_EQ_INT(hook.next, 0);
}

MR_TEST(hook, add) {
    mr_ptr_t buf[4];
    mr_hook_t hook;

    /* Init hook */
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)test_hook_entry), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 1);
}

typedef void(test_hook_fn_t)(void);

static int test_hook_sum;

static void test_hook_add1(void) {
    test_hook_sum += 1;
}

static void test_hook_add2(void) {
    test_hook_sum += 2;
}

MR_TEST(hook, each) {
    test_hook_fn_t *entry;
    mr_ptr_t buf[4];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    test_hook_sum = 0;
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)test_hook_add1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)test_hook_add2), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)test_hook_add1), 0);

    /* Call registered hooks */
    MR_HOOK_EACH(i, entry, test_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_ASSERT_EQ_INT(test_hook_sum, 4);
    MR_TEST_ASSERT_EQ_PTR(hook.entry[0], (mr_ptr_t)test_hook_add1);
    MR_TEST_ASSERT_EQ_PTR(hook.entry[1], (mr_ptr_t)test_hook_add2);
}

MR_TEST(hook, zero_size) {
    mr_hook_t hook;

    /* Init hook */
    mr_hook_init(&hook, MR_NULL, 0);
    MR_TEST_ASSERT_EQ_INT(hook.size, 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)test_hook_entry),
                          -MR_ENOMEM);
}

/* Helpers */
typedef void(deep_hook_fn_t)(void);

typedef struct {
    int id;
} deep_hook_data_t;

static int deep_hook_count;
static int deep_hook_seq[8];
static int deep_hook_seq_n;
static mr_hook_t *deep_hook_self;
static int deep_hook_expanded;

static void deep_hook_mark1(void) {
    deep_hook_count += 1;
    if (deep_hook_seq_n < 8) {
        deep_hook_seq[deep_hook_seq_n++] = 1;
    }
}

static void deep_hook_mark2(void) {
    deep_hook_count += 2;
    if (deep_hook_seq_n < 8) {
        deep_hook_seq[deep_hook_seq_n++] = 2;
    }
}

static void deep_hook_mark3(void) {
    deep_hook_count += 3;
    if (deep_hook_seq_n < 8) {
        deep_hook_seq[deep_hook_seq_n++] = 3;
    }
}

static void deep_hook_expand(void) {
    deep_hook_count += 1;

    /* On the first call add another entry to the hook being iterated */
    if (!deep_hook_expanded) {
        deep_hook_expanded = 1;
        mr_hook_add(deep_hook_self, (mr_ptr_t)deep_hook_expand);
    }
}

MR_TEST(hook, deep_fill_to_capacity) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[3];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    deep_hook_seq_n = 0;
    mr_hook_init(&hook, buf, 3);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark2), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark3), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 3);

    /* Check fill to capacity */
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_ASSERT_EQ_UINT(i, hook.size);
    MR_TEST_ASSERT_EQ_INT(deep_hook_count, 6);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[1], 2);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[2], 3);
}

MR_TEST(hook, deep_overflow_keeps_state) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[2];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    deep_hook_seq_n = 0;
    mr_hook_init(&hook, buf, 2);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark2), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark3),
                          -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_INT(hook.next, 2);

    /* Iteration must still run exactly the stored entries in order */
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_ASSERT_EQ_INT(deep_hook_count, 3);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[1], 2);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq_n, 2);

    /* Repeated overflow must keep failing without side effects */
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark3),
                          -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_INT(hook.next, 2);
}

MR_TEST(hook, deep_each_empty) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[4];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    mr_hook_init(&hook, buf, 4);
    i = 123;
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
        deep_hook_count++;
    }
    MR_TEST_ASSERT_EQ_INT(deep_hook_count, 0);
    MR_TEST_ASSERT_EQ_INT(i, 0);
}

MR_TEST(hook, deep_duplicate_entries) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[2];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    mr_hook_init(&hook, buf, 2);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);

    /* Check duplicate entries */
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_ASSERT_EQ_INT(deep_hook_count, 2);
    MR_TEST_ASSERT_EQ_PTR(hook.entry[0], hook.entry[1]);
}

MR_TEST(hook, deep_data_pointers) {
    deep_hook_data_t *entry;
    deep_hook_data_t a, b;
    mr_ptr_t buf[2];
    mr_hook_t hook;
    mr_uint32_t i;
    int seen;

    /* Init hook */
    a.id = 11;
    b.id = 22;
    mr_hook_init(&hook, buf, 2);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)&a), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)&b), 0);

    /* Check data pointers */
    seen = 0;
    MR_HOOK_EACH(i, entry, deep_hook_data_t, &hook) {
        seen += entry->id;
    }
    MR_TEST_ASSERT_EQ_INT(seen, 33);
    MR_TEST_ASSERT_EQ_PTR(hook.entry[0], &a);
    MR_TEST_ASSERT_EQ_PTR(hook.entry[1], &b);
}

MR_TEST(hook, deep_each_rereads_next) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[4];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    deep_hook_expanded = 0;
    deep_hook_self = &hook;
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_expand), 0);

    /* MR_HOOK_EACH re-evaluates next every step so the new entry runs too */
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_EXPECT_EQ_INT(deep_hook_count, 2);
    MR_TEST_EXPECT_EQ_INT(hook.next, 2);
}

MR_TEST(hook, deep_add_after_each_keeps_order) {
    deep_hook_fn_t *entry;
    mr_ptr_t buf[4];
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    deep_hook_seq_n = 0;
    mr_hook_init(&hook, buf, 4);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);

    /* Check hook insertion order */
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }

    /* Add hook */
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark2), 0);
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
    }
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[0], 1);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[1], 1);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq[2], 2);
    MR_TEST_ASSERT_EQ_INT(deep_hook_seq_n, 3);
}

MR_TEST(hook, deep_zero_size_each) {
    deep_hook_fn_t *entry;
    mr_hook_t hook;
    mr_uint32_t i;

    /* Init hook */
    deep_hook_count = 0;
    mr_hook_init(&hook, MR_NULL, 0);
    i = 7;
    MR_HOOK_EACH(i, entry, deep_hook_fn_t, &hook) {
        entry();
        deep_hook_count++;
    }
    MR_TEST_ASSERT_EQ_INT(deep_hook_count, 0);
    MR_TEST_EXPECT_EQ_INT(i, 0);
}

MR_TEST(hook, deep_next_monotonic) {
    mr_ptr_t buf[5];
    mr_hook_t hook;

    /* Init hook */
    mr_hook_init(&hook, buf, 5);
    MR_TEST_ASSERT_EQ_INT(hook.next, 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 1);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark2), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 2);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark3), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 3);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark2), 0);
    MR_TEST_ASSERT_EQ_INT(hook.next, 5);
    MR_TEST_ASSERT_EQ_INT(mr_hook_add(&hook, (mr_ptr_t)deep_hook_mark3),
                          -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_INT(hook.next, 5);
}
#endif /* defined(MR_USE_TEST) */
