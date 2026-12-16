/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-08-14        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_FS)
#include <mrX.h>
#include "expect.h"
#include <mrX/test/fs/fs_test.h>

/* Mock FS that returns a non-directory root from mount */
static mr_err_t registry_badroot_mount(mr_sblock_t *sb, const char *source,
                                       int flags, void *data);
static mr_err_t registry_good_mount(mr_sblock_t *sb, const char *source,
                                    int flags, void *data);
static void registry_good_unmount(mr_sblock_t *sb);

static mr_file_system_t __registry_badroot_fs
    = MR_FILE_SYSTEM_INIT("badrootfs", registry_badroot_mount, MR_NULL);
static mr_file_system_t __registry_good_fs = MR_FILE_SYSTEM_INIT(
    "registryfs", registry_good_mount, registry_good_unmount);

static mr_size_t __registry_unmount_calls;

static mr_err_t registry_badroot_mount(mr_sblock_t *sb, const char *source,
                                       int flags, void *data) {
    MR_IGNORE(source);
    MR_IGNORE(flags);
    MR_IGNORE(data);

    sb->root = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    return sb->root ? 0 : -MR_ENOMEM;
}

static mr_err_t registry_good_mount(mr_sblock_t *sb, const char *source,
                                    int flags, void *data) {
    MR_IGNORE(source);
    MR_IGNORE(flags);
    MR_IGNORE(data);

    sb->root = mr_inode_create(MR_INODE_DIR, MR_NULL, MR_NULL, MR_NULL);
    return sb->root ? 0 : -MR_ENOMEM;
}

static void registry_good_unmount(mr_sblock_t *sb) {
    MR_IGNORE(sb);

    __registry_unmount_calls++;
}

MR_TEST(fs, registry) {
    mr_file_system_t *found;
    mr_dentry_t *dentry;
    mr_inode_t *inode;
    mr_err_t ret;

    /* Register the mock file-systems */
    ret = mr_file_system_register(&__registry_badroot_fs);
    FS_EXPECT_EQ_INT("register badrootfs", ret, 0);
    ret = mr_file_system_register(&__registry_good_fs);
    FS_EXPECT_EQ_INT("register registryfs", ret, 0);

    /* Duplicate name or pointer is rejected */
    ret = mr_file_system_register(&__registry_good_fs);
    FS_EXPECT_EQ_INT("duplicate pointer", ret, -MR_EEXIST);
    ret = mr_file_system_register(&__registry_badroot_fs);
    FS_EXPECT_EQ_INT("duplicate name", ret, -MR_EEXIST);

    /* Linear registration: name lookup */
    found = mr_file_system_find("registryfs");
    FS_EXPECT_EQ_INT("find registryfs", found != MR_NULL, MR_TRUE);
    found = mr_file_system_find("no-such-fs");
    FS_EXPECT_EQ_INT("find missing", found == MR_NULL, MR_TRUE);

    /* A mount whose root inode is not a directory raises -ENOTDIR */
    ret = fs_test_mount_root("badrootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount badrootfs", ret, -MR_ENOTDIR);

    /* A well-formed mount releases the backend on unmount */
    __registry_unmount_calls = 0;
    ret = fs_test_mount_root("registryfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount registryfs", ret, 0);
    if (ret != 0) {
        return;
    }
    FS_EXPECT_EQ_INT("unmount registryfs", mr_fs_umount("/"), 0);
    FS_EXPECT_EQ_INT("unmount called", (mr_int64_t)__registry_unmount_calls, 1);

    /* Static dentry lifecycle */
    dentry = mr_malloc(sizeof(mr_dentry_t));
    if (dentry) {
        ret = mr_dentry_init(dentry, MR_NULL, "%s", "static-name");
        FS_EXPECT_EQ_INT("static dentry init", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("static dentry del", mr_dentry_del(dentry), 0);
        }
        mr_free(dentry);
    }

    /* Static inode lifecycle */
    inode = mr_malloc(sizeof(mr_inode_t));
    if (inode) {
        ret = mr_inode_init(inode, MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
        FS_EXPECT_EQ_INT("static inode init", ret, 0);
        if (ret == 0) {
            mr_inode_put(inode);
        }
        mr_free(inode);
    }
    return;
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) */
