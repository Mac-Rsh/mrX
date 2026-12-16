/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-07-20        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_FS) && defined(MR_USE_FS_ROOTFS)
#include <mrX.h>
#include <mrX/fs/mr_fs_dentry.h>
#include <mrX/fs/mr_fs_struct.h>

MR_TEST(fs, nsp_init_root_get_failure) {
    mr_fs_struct_t fs_struct;
    mr_fs_struct_t *current;
    mr_atomic_t saved;
    mr_err_t ret;

    /* Get the active namespace and preserve the root reference */
    current = mr_fs_struct_current();
    MR_TEST_ASSERT_NE_PTR(current, MR_NULL);
    MR_TEST_ASSERT_NE_PTR(current->root, MR_NULL);
    saved = mr_atomic_load(&current->root->parent.magic_ref);
    fs_struct.root = current->root;
    fs_struct.cwd = current->root;

    /* Force the first root reference acquisition to fail */
    mr_atomic_store(&current->root->parent.magic_ref, MR_REF_MAGIC);
    ret = mr_fs_struct_init(&fs_struct);
    mr_atomic_store(&current->root->parent.magic_ref, saved);

    MR_TEST_ASSERT_EQ_INT(ret, -MR_EINVAL);
    MR_TEST_ASSERT_EQ_PTR(fs_struct.root, MR_NULL);
    MR_TEST_ASSERT_EQ_PTR(fs_struct.cwd, MR_NULL);
}

MR_TEST(fs, nsp_root_lock_and_init) {
    mr_fs_struct_t fs_struct;
    mr_fs_struct_t *current;
    mr_dentry_t *root;
    mr_atomic_t saved;
    mr_err_t ret;
    int mask;

    /* Init test data */
    fs_struct = (mr_fs_struct_t){0};

    /* Check file system root */
    root = mr_fs_struct_root();
    MR_TEST_ASSERT_NE_PTR(root, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_dentry_is_root(root), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_dentry_is_root(MR_NULL), MR_FALSE);

    /* Check current directory */
    current = mr_fs_struct_current();
    MR_TEST_ASSERT_NE_PTR(current, MR_NULL);
    MR_TEST_ASSERT_EQ_PTR(current->root, root);

    /* Lock namespace */
    mask = mr_fs_struct_lock();
    mr_fs_struct_unlock(mask);

    /* Init namespace */
    saved = mr_atomic_load(&root->parent.magic_ref);
    ret = mr_fs_struct_init(&fs_struct);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_PTR(fs_struct.root, root);
    MR_TEST_EXPECT_EQ_PTR(fs_struct.cwd, root);
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&root->parent.magic_ref), saved + 2);
    if (fs_struct.root != MR_NULL) {
        mr_dentry_put(fs_struct.root);
    }
    if (fs_struct.cwd != MR_NULL) {
        mr_dentry_put(fs_struct.cwd);
    }
    MR_TEST_EXPECT_EQ_INT(mr_atomic_load(&root->parent.magic_ref), saved);
}

#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) &&                        \
          defined(MR_USE_FS_ROOTFS) */
