/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_object.h>
#include <mrX/libc/mr_string.h>

/* Mock state */
static int test_object_statik_release_called;
static int test_object_dynamic_release_called;

static void test_object_statik_release(struct mr_object *obj) {
    MR_IGNORE(obj);
    test_object_statik_release_called++;
}

static void test_object_dynamic_release(struct mr_object *obj) {
    MR_IGNORE(obj);
    test_object_dynamic_release_called++;
}

/* Define test clazzes */
MR_CLAZZES_DEFINE(test_object, test_object_statik_release,
                  test_object_dynamic_release, MR_NULL);

/* Sub-object mock state */
static int test_sub_object_statik_release_called;
static int test_sub_object_dynamic_release_called;

static void test_sub_object_statik_release(struct mr_object *obj) {
    MR_IGNORE(obj);
    test_sub_object_statik_release_called++;
}

static void test_sub_object_dynamic_release(struct mr_object *obj) {
    MR_IGNORE(obj);
    test_sub_object_dynamic_release_called++;
}

/* Define sub clazzes (inherits from test_object) */
MR_CLAZZES_DEFINE(test_sub_object, test_sub_object_statik_release,
                  test_sub_object_dynamic_release,
                  MR_CLAZZES_STATIK(test_object));

static void test_object_reset(void) {
    test_object_statik_release_called = 0;
    test_object_dynamic_release_called = 0;
    test_sub_object_statik_release_called = 0;
    test_sub_object_dynamic_release_called = 0;
}

MR_TEST(object, init_normal) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));

    /* Delete object */
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_INITED(&obj), MR_TRUE);
        MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj),
                              MR_CLAZZES_STATIK(test_object));
        mr_object_del(&obj);
    }
}

MR_TEST(object, init_null_obj) {
    mr_err_t ret;

    /* Check null object init */
    test_object_reset();
    ret = mr_object_init(MR_NULL, MR_CLAZZES_STATIK(test_object));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
}

MR_TEST(object, init_null_clazz) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init with null class */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    ret = mr_object_init(&obj, MR_NULL);

    /* Check null class initialization */
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check class and release */
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_INITED(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_NULL);
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 0);
}

MR_TEST(object, init_already_inited) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    mr_object_del(&obj);
}

MR_TEST(object, del_normal) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_object_dynamic_release_called, 1);
}

MR_TEST(object, del_null) {
    /* Check null deletion */
    test_object_reset();
    mr_object_del(MR_NULL);
    MR_TEST_ASSERT_EQ_INT(test_object_statik_release_called, 0);
    MR_TEST_ASSERT_EQ_INT(test_object_dynamic_release_called, 0);
}

MR_TEST(object, del_uninit) {
    mr_object_t obj;

    /* Reset test state */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    mr_object_del(&obj);

    /* Delete uninitialized object */
    MR_TEST_ASSERT_EQ_INT(test_object_statik_release_called, 0);
    MR_TEST_ASSERT_EQ_INT(test_object_dynamic_release_called, 0);
}

static void test_object_expect_put(volatile mr_uint32_t *__test_status,
                                   mr_object_t *obj, int *refs_held,
                                   mr_bool_t expected) {
    mr_bool_t ret;

    if (*refs_held <= 0) {
        MR_TEST_EXPECT_GT_INT(*refs_held, 0);
        return;
    }

    ret = mr_object_put(obj);
    (*refs_held)--;
    MR_TEST_EXPECT_EQ_INT(ret, expected);
    if (ret == MR_TRUE) {
        *refs_held = 0;
    }
}

static void test_object_cleanup_refs(mr_object_t *obj, int *refs_held) {
    while (*refs_held > 0) {
        if (mr_object_put(obj) == MR_TRUE) {
            *refs_held = 0;
            return;
        }
        (*refs_held)--;
    }
}

MR_TEST(object, get_put_refcount) {
    mr_object_t *ret_obj;
    mr_object_t obj;
    int refs_held;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }
    refs_held = 1;

    /* Get object reference */
    ret_obj = mr_object_get(&obj);
    if (ret_obj != MR_NULL) {
        refs_held++;
    }
    MR_TEST_EXPECT_EQ_PTR(ret_obj, &obj);

    ret_obj = mr_object_get(&obj);
    if (ret_obj != MR_NULL) {
        refs_held++;
    }
    MR_TEST_EXPECT_EQ_PTR(ret_obj, &obj);

    /* Check reference count */
    test_object_expect_put(__test_status, &obj, &refs_held, MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 0);

    test_object_expect_put(__test_status, &obj, &refs_held, MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 0);

    test_object_expect_put(__test_status, &obj, &refs_held, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 1);

    /* Clean up test resources */
    test_object_cleanup_refs(&obj, &refs_held);
}

MR_TEST(object, get_null) {
    mr_object_t *ret_obj;

    /* Check null reference */
    test_object_reset();
    ret_obj = mr_object_get(MR_NULL);
    MR_TEST_ASSERT_EQ_PTR(ret_obj, MR_NULL);
}

MR_TEST(object, get_uninit) {
    mr_object_t *ret_obj;
    mr_object_t obj;

    /* Reset test state */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    ret_obj = mr_object_get(&obj);
    MR_TEST_ASSERT_EQ_PTR(ret_obj, MR_NULL);
}

MR_TEST(object, put_null) {
    mr_bool_t ret_bool;

    /* Check null reference put */
    test_object_reset();
    ret_bool = mr_object_put(MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret_bool, MR_TRUE);
}

MR_TEST(object, put_uninit) {
    mr_bool_t ret_bool;
    mr_object_t obj;

    /* Reset test state */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    ret_bool = mr_object_put(&obj);
    MR_TEST_ASSERT_EQ_INT(ret_bool, MR_TRUE);
}

MR_TEST(object, is_clazzes) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_CLAZZES(&obj, test_object), MR_TRUE);
    mr_object_del(&obj);
}

MR_TEST(object, lifecycle) {
    mr_object_t *obj1, *obj2, *obj3;
    mr_object_t obj;
    int refs_held;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }
    refs_held = 1;

    /* Get object reference */
    obj1 = mr_object_get(&obj);
    if (obj1 != MR_NULL) {
        refs_held++;
    }
    obj2 = mr_object_get(&obj);
    if (obj2 != MR_NULL) {
        refs_held++;
    }
    obj3 = mr_object_get(&obj);
    if (obj3 != MR_NULL) {
        refs_held++;
    }

    /* Check object lifecycle */
    MR_TEST_EXPECT_EQ_PTR(obj1, &obj);
    MR_TEST_EXPECT_EQ_PTR(obj2, &obj);
    MR_TEST_EXPECT_EQ_PTR(obj3, &obj);

    test_object_expect_put(__test_status, &obj, &refs_held, MR_FALSE);
    test_object_expect_put(__test_status, &obj, &refs_held, MR_FALSE);
    test_object_expect_put(__test_status, &obj, &refs_held, MR_FALSE);
    test_object_expect_put(__test_status, &obj, &refs_held, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_object_dynamic_release_called, 1);

    /* Clean up test resources */
    test_object_cleanup_refs(&obj, &refs_held);
}

MR_TEST(object, derive_normal) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(test_sub_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        mr_object_del(&obj);
        return;
    }
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj),
                          MR_CLAZZES_STATIK(test_sub_object));
    mr_object_del(&obj);
}

MR_TEST(object, derive_null_obj) {
    mr_err_t ret;

    /* Reset test state */
    test_object_reset();
    ret = mr_object_derive(MR_NULL, MR_CLAZZES_STATIK(test_object));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
}

MR_TEST(object, derive_null_clazz) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    mr_object_del(&obj);
}

MR_TEST(object, derive_uninit) {
    mr_object_t obj;
    mr_err_t ret;

    /* Reset test state */
    test_object_reset();
    mr_memset(&obj, 0, sizeof(obj));
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(test_sub_object));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
}

MR_TEST(object, derive_not_subclass) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_DYNAMIC(test_object));
    MR_TEST_ASSERT_EQ_INT(ret, -MR_EPERM);
    mr_object_del(&obj);
}

MR_TEST(object, derive_same_clazz) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    mr_object_del(&obj);
}

MR_TEST(object, derive_del_release) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_DYNAMIC(test_sub_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        mr_object_del(&obj);
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 1);
    MR_TEST_EXPECT_EQ_INT(test_sub_object_dynamic_release_called, 1);
}

MR_TEST(object, derive_get_after) {
    mr_object_t *ret_obj;
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(test_sub_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        mr_object_del(&obj);
        return;
    }

    /* Get object reference */
    ret_obj = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(ret_obj, &obj);
    if (ret_obj != MR_NULL) {
        mr_object_put(&obj);
    }
    mr_object_del(&obj);
}

MR_TEST(object, clazz_is_kind_of_self) {
    /* Reset test state */
    test_object_reset();
    MR_TEST_EXPECT_EQ_INT(mr_clazz_is_kind_of(MR_CLAZZES_STATIK(test_object),
                                              MR_CLAZZES_STATIK(test_object)),
                          MR_TRUE);
}

MR_TEST(object, clazz_is_kind_of_chain) {
    /* Reset test state */
    test_object_reset();
    MR_TEST_EXPECT_EQ_INT(
        mr_clazz_is_kind_of(MR_CLAZZES_STATIK(test_sub_object),
                            MR_CLAZZES_STATIK(test_object)),
        MR_TRUE);
}

MR_TEST(object, clazz_is_kind_of_unrelated) {
    /* Reset test state */
    test_object_reset();
    MR_TEST_EXPECT_EQ_INT(
        mr_clazz_is_kind_of(MR_CLAZZES_STATIK(test_object),
                            MR_CLAZZES_STATIK(test_sub_object)),
        MR_FALSE);
}

MR_TEST(object, clazz_is_kind_of_null) {
    /* Reset test state */
    test_object_reset();
    MR_TEST_EXPECT_EQ_INT(
        mr_clazz_is_kind_of(MR_NULL, MR_CLAZZES_STATIK(test_object)), MR_FALSE);
}

MR_TEST(object, clazz_init_runtime) {
    mr_clazz_t runtime_clazz;
    mr_object_t obj;
    mr_err_t ret;

    /* Init class */
    test_object_reset();
    mr_clazz_init(&runtime_clazz, "runtime", test_object_statik_release,
                  MR_NULL);
    ret = mr_object_init(&obj, &runtime_clazz);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), &runtime_clazz);
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_object_statik_release_called, 1);
}

MR_TEST(object, get_after_del) {
    mr_object_t *ret_obj;
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    ret_obj = mr_object_get(&obj);
    MR_TEST_ASSERT_EQ_PTR(ret_obj, MR_NULL);
}

MR_TEST(object, put_after_del) {
    mr_bool_t ret_bool;
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_object_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(test_object));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    ret_bool = mr_object_put(&obj);
    MR_TEST_ASSERT_EQ_INT(ret_bool, MR_TRUE);
}

MR_TEST(object, release_chain_null_release) {
    mr_clazz_t parent;
    mr_clazz_t child;
    mr_object_t obj;
    mr_err_t ret;

    /* Init class */
    test_object_reset();
    mr_clazz_init(&parent, "parent", MR_NULL, MR_NULL);
    mr_clazz_init(&child, "child", test_object_dynamic_release, &parent);
    ret = mr_object_init(&obj, &child);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_object_dynamic_release_called, 1);
}

/* Constants */

/* Container type with an embedded object as first member */
typedef struct test_deep_container {
    mr_object_t object;
    int payload;
} test_deep_container_t;

/* Release handler identifiers recorded in the call order trace */
#define TEST_DEEP_BASE_STATIK_ID        1
#define TEST_DEEP_BASE_DYNAMIC_ID       2
#define TEST_DEEP_MID_STATIK_ID         3
#define TEST_DEEP_MID_DYNAMIC_ID        4
#define TEST_DEEP_LEAF_STATIK_ID        5
#define TEST_DEEP_LEAF_DYNAMIC_ID       6

#define TEST_DEEP_ORDER_MAX             16

/* Mock state */

/* Call order trace of release handlers and last released object */
static int test_deep_order[TEST_DEEP_ORDER_MAX];
static int test_deep_order_count;
static mr_object_t *test_deep_last_released;

static void test_deep_record(int id, mr_object_t *obj) {
    if (test_deep_order_count < TEST_DEEP_ORDER_MAX) {
        test_deep_order[test_deep_order_count] = id;
    }
    test_deep_order_count++;
    test_deep_last_released = obj;
}

static void test_deep_base_statik_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_BASE_STATIK_ID, obj);
}

static void test_deep_base_dynamic_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_BASE_DYNAMIC_ID, obj);
}

static void test_deep_mid_statik_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_MID_STATIK_ID, obj);
}

static void test_deep_mid_dynamic_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_MID_DYNAMIC_ID, obj);
}

static void test_deep_leaf_statik_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_LEAF_STATIK_ID, obj);
}

static void test_deep_leaf_dynamic_release(struct mr_object *obj) {
    test_deep_record(TEST_DEEP_LEAF_DYNAMIC_ID, obj);
}

static void test_deep_other_statik_release(struct mr_object *obj) {
    MR_IGNORE(obj);
}

static void test_deep_other_dynamic_release(struct mr_object *obj) {
    MR_IGNORE(obj);
}

/* Define test clazzes (three level inheritance chain plus an unrelated root) */
MR_CLAZZES_DEFINE(deep_base, test_deep_base_statik_release,
                  test_deep_base_dynamic_release, MR_NULL);
MR_CLAZZES_DEFINE(deep_mid, test_deep_mid_statik_release,
                  test_deep_mid_dynamic_release, MR_CLAZZES_STATIK(deep_base));
MR_CLAZZES_DEFINE(deep_leaf, test_deep_leaf_statik_release,
                  test_deep_leaf_dynamic_release, MR_CLAZZES_STATIK(deep_mid));
MR_CLAZZES_DEFINE(deep_other, test_deep_other_statik_release,
                  test_deep_other_dynamic_release, MR_NULL);

static void test_deep_reset(void) {
    test_deep_order_count = 0;
    test_deep_last_released = MR_NULL;
}

MR_TEST(object, release_chain_order_statik) {
    mr_object_t obj;
    int expected[3];
    mr_err_t ret;
    int i;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_leaf));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    /* Potential bug: the release chain runs super first and derived last,
       which inverts the conventional destructor order, verify intention */
    expected[0] = TEST_DEEP_BASE_STATIK_ID;
    expected[1] = TEST_DEEP_MID_STATIK_ID;
    expected[2] = TEST_DEEP_LEAF_STATIK_ID;
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 3);
    for (i = 0; i < 3; i++) {
        MR_TEST_EXPECT_EQ_INT(test_deep_order[i], expected[i]);
    }
}

MR_TEST(object, release_chain_order_dynamic) {
    mr_object_t obj;
    int expected[3];
    mr_err_t ret;
    int i;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(deep_leaf));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    /* The dynamic leaf clazz has the static mid clazz as its super */
    expected[0] = TEST_DEEP_BASE_STATIK_ID;
    expected[1] = TEST_DEEP_MID_STATIK_ID;
    expected[2] = TEST_DEEP_LEAF_DYNAMIC_ID;
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 3);
    for (i = 0; i < 3; i++) {
        MR_TEST_EXPECT_EQ_INT(test_deep_order[i], expected[i]);
    }
}

MR_TEST(object, release_once_with_multiple_refs) {
    mr_object_t *got;
    mr_object_t obj;
    int expected[3];
    mr_err_t ret;
    int i;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_leaf));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Get object reference */
    got = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(got, &obj);
    got = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(got, &obj);

    /* Drop the initial ref, the object must survive */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);

    /* Put object reference */
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);

    /* Last put ends the life cycle and releases the whole chain once */
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    expected[0] = TEST_DEEP_BASE_STATIK_ID;
    expected[1] = TEST_DEEP_MID_STATIK_ID;
    expected[2] = TEST_DEEP_LEAF_STATIK_ID;
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 3);
    for (i = 0; i < 3; i++) {
        MR_TEST_EXPECT_EQ_INT(test_deep_order[i], expected[i]);
    }
}

MR_TEST(object, del_with_held_refs_not_terminal) {
    mr_object_t *got;
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Get object reference */
    got = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(got, &obj);

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);

    /* Get object reference */
    got = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(got, &obj);
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
}

MR_TEST(object, derive_dynamic_child_of_statik_parent) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_DYNAMIC(deep_mid));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        mr_object_del(&obj);
        return;
    }
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_CLAZZES_DYNAMIC(deep_mid));

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 2);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[0], TEST_DEEP_BASE_STATIK_ID);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[1], TEST_DEEP_MID_DYNAMIC_ID);
}

MR_TEST(object, derive_statik_child_of_dynamic_parent) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(deep_mid));
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EPERM);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_CLAZZES_DYNAMIC(deep_base));
    mr_object_del(&obj);
}

MR_TEST(object, derive_back_to_super_denied) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(deep_mid));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        mr_object_del(&obj);
        return;
    }

    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EPERM);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_CLAZZES_STATIK(deep_mid));
    mr_object_del(&obj);
}

MR_TEST(object, derive_unrelated_root_denied) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(deep_other));
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EPERM);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_CLAZZES_STATIK(deep_base));
    mr_object_del(&obj);
}

MR_TEST(object, is_clazzes_super_chain) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_DYNAMIC(deep_mid));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object class */
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_CLAZZES(&obj, deep_mid), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_CLAZZES(&obj, deep_base), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_CLAZZES(&obj, deep_leaf), MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_CLAZZES(&obj, deep_other), MR_FALSE);

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 2);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[0], TEST_DEEP_BASE_STATIK_ID);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[1], TEST_DEEP_MID_DYNAMIC_ID);
}

MR_TEST(object, reinit_after_del_resurrect) {
    mr_object_t *got;
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);

    /* Init object */
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_INITED(&obj), MR_TRUE);
    got = mr_object_get(&obj);
    MR_TEST_EXPECT_EQ_PTR(got, &obj);
    if (got == MR_NULL) {
        return;
    }

    /* Drop the extra reference before deleting so the lifecycle can end */
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_FALSE);

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 2);
}

MR_TEST(object, put_repeatedly_after_eol) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);

    /* Put object reference */
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
    MR_TEST_EXPECT_EQ_PTR(mr_object_get(&obj), MR_NULL);
}

MR_TEST(object, release_receives_same_object) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
    MR_TEST_EXPECT_EQ_PTR(test_deep_last_released, &obj);
}

MR_TEST(object, get_at_max_count) {
    mr_object_t obj;
    mr_uint32_t i;

    test_deep_reset();
    MR_TEST_ASSERT_EQ_INT(mr_object_init(&obj, MR_CLAZZES_STATIK(deep_leaf)), 0);
    for (i = 1; i < MR_REF_COUNT_MAX; i++) {
        if (mr_object_get(&obj) != &obj) {
            break;
        }
    }
    MR_TEST_ASSERT_EQ_UINT(i, MR_REF_COUNT_MAX);
#if (!defined(MR_USE_ASSERT) && !defined(MR_USE_ASSERT_STD)                    \
     && !defined(MR_USE_ASSERT_3RD))                                           \
    || (defined(MR_USE_ASSERT_STD) && defined(NDEBUG))
    MR_TEST_EXPECT_EQ_PTR(mr_object_get(&obj), MR_NULL);
#endif
    MR_TEST_ASSERT_EQ_INT(MR_OBJECT_IS_INITED(&obj), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(MR_REF_COUNT(obj.magic_ref), MR_REF_COUNT_MAX);
    MR_TEST_ASSERT_EQ_INT(mr_object_put(&obj), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(mr_object_get(&obj), &obj);

    /* Only the final put may release the class chain */
    for (i = 1; i < MR_REF_COUNT_MAX; i++) {
        if (mr_object_put(&obj) != MR_FALSE) {
            break;
        }
    }
    MR_TEST_ASSERT_EQ_UINT(i, MR_REF_COUNT_MAX);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 3);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[0], TEST_DEEP_BASE_STATIK_ID);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[1], TEST_DEEP_MID_STATIK_ID);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[2], TEST_DEEP_LEAF_STATIK_ID);
}

MR_TEST(object, many_get_put_cycles) {
    mr_object_t *got;
    mr_object_t obj;
    mr_err_t ret;
    int i;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check repeated references */
    for (i = 0; i < 50; i++) {
        got = mr_object_get(&obj);
        MR_TEST_ASSERT_EQ_PTR(got, &obj);
        if (got == MR_NULL) {
            mr_object_del(&obj);
            return;
        }
        MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_FALSE);
        MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);
    }

    /* Put object reference */
    MR_TEST_EXPECT_EQ_INT(mr_object_put(&obj), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
}

MR_TEST(object, embedded_object_container) {
    test_deep_container_t c;
    mr_object_t *from_ref;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    mr_memset(&c, 0, sizeof(c));
    ret = mr_object_init(&c.object, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Macro casts apply to the container as object is the first member */
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_INITED(&c), MR_TRUE);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&c), MR_CLAZZES_STATIK(deep_base));

    /* Container recovery from the ref member yields the object itself */
    from_ref = MR_CONTAINER_OF(&c.object.magic_ref, mr_object_t, magic_ref);
    MR_TEST_EXPECT_EQ_PTR(from_ref, &c.object);

    /* Delete object */
    c.payload = 7;
    MR_TEST_EXPECT_EQ_INT(c.payload, 7);
    mr_object_del(&c.object);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
}

MR_TEST(object, init_null_clazz_derive_eperm) {
    mr_object_t obj;
    mr_err_t ret;

    /* Init object */
    test_deep_reset();
    ret = mr_object_init(&obj, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check object derive */
    ret = mr_object_derive(&obj, MR_CLAZZES_STATIK(deep_base));
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EPERM);
    MR_TEST_EXPECT_EQ_PTR(MR_OBJECT_CLAZZ(&obj), MR_NULL);
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 0);
}

MR_TEST(object, null_release_middle_chain) {
    mr_clazz_t base;
    mr_clazz_t leaf;
    mr_object_t obj;
    mr_clazz_t mid;
    mr_err_t ret;

    /* Init class */
    test_deep_reset();
    mr_clazz_init(&base, "base", MR_NULL, MR_NULL);
    mr_clazz_init(&mid, "mid", MR_NULL, &base);
    mr_clazz_init(&leaf, "leaf", test_deep_base_statik_release, &mid);
    ret = mr_object_init(&obj, &leaf);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret != 0) {
        return;
    }

    /* Delete object */
    mr_object_del(&obj);
    MR_TEST_EXPECT_EQ_INT(test_deep_order_count, 1);
    MR_TEST_EXPECT_EQ_INT(test_deep_order[0], TEST_DEEP_BASE_STATIK_ID);
    MR_TEST_EXPECT_EQ_PTR(test_deep_last_released, &obj);
}
#endif /* defined(MR_USE_TEST) */
