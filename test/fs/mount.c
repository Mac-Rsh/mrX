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
#include <mrX/fs/mr_fs_struct.h>
#include <mrX/test/fs/fs_test.h>

#if defined(MR_USE_FS_RAMFS)
/* Failing filesystem mount state */
static mr_size_t __fs_mount_fail_calls;

static mr_err_t fs_mount_fail_mount(mr_sblock_t *sb, const char *source,
                                    int flags, void *data);

static mr_file_system_t __fs_mount_fail
    = MR_FILE_SYSTEM_INIT("mountfail", fs_mount_fail_mount, MR_NULL);

static mr_err_t fs_mount_fail_mount(mr_sblock_t *sb, const char *source,
                                    int flags, void *data) {
    MR_IGNORE(sb);
    MR_IGNORE(source);
    MR_IGNORE(flags);
    MR_IGNORE(data);

    /* Record the callback before rejecting the mount */
    __fs_mount_fail_calls++;
    return -MR_ENOMEM;
}

static void fs_mount_register(volatile mr_uint32_t *__test_status,
                              const char *name, mr_file_system_t *fs) {
    mr_err_t ret;

    /* Reuse the test-owned registration on repeated test runs */
    ret = mr_file_system_register(fs);
    if ((ret == -MR_EEXIST) && (mr_file_system_find(fs->name) == fs)) {
        ret = 0;
    }
    FS_EXPECT_EQ_INT(name, ret, 0);
}

static void fs_mount_stat_expect(volatile mr_uint32_t *__test_status,
                                 const char *path, mr_err_t expected) {
    mr_stat_t stat;

    FS_EXPECT_EQ_INT(path, fs_test_stat(path, &stat), expected);
}

static void fs_mount_cwd_expect(volatile mr_uint32_t *__test_status,
                                const char *expected) {
    char cwd[MR_CFG_FS_PATH_LEN];
    mr_ssize_t ret;

    /* Get current directory */
    ret = mr_fs_getcwd(cwd, sizeof(cwd));
    FS_EXPECT_EQ_INT("getcwd length", ret, (mr_int64_t)mr_strlen(expected));
    if (ret >= 0) {
        MR_TEST_EXPECT_EQ_INT(mr_strcmp(cwd, expected), 0);
    }
    return;
}

static void fs_mount_restore_struct(mr_dentry_t *root, mr_dentry_t *cwd) {
    mr_dentry_t *old_root, *old_cwd;
    mr_fs_struct_t *fs_struct;
    int mask;

    /* Get current file-system namespace */
    fs_struct = mr_fs_struct_current();
    if (!fs_struct) {
        return;
    }

    /* Restore saved context */
    mask = mr_fs_struct_lock();
    old_root = fs_struct->root;
    old_cwd = fs_struct->cwd;
    fs_struct->root = root;
    fs_struct->cwd = cwd;
    mr_fs_struct_unlock(mask);

    /* Drop replaced namespace references */
    mr_dentry_put(old_root);
    mr_dentry_put(old_cwd);
}

MR_TEST(fs, mount) {
    mr_dentry_t *saved_root, *saved_cwd;
    mr_fs_struct_t *fs_struct;
    mr_file_t file;
    mr_err_t ret;
    int mask;

    /* Check mount operations */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Register a filesystem which rejects mount requests */
    fs_mount_register(__test_status, "register mountfail", &__fs_mount_fail);

    /* Mount the root filesystem */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check mount request validation */
    FS_EXPECT_EQ_INT("repeat root mount",
                     mr_fs_mount(MR_NULL, "/", "ramfs", 0, MR_NULL), -MR_EBUSY);
    FS_EXPECT_EQ_INT("unknown filesystem",
                     mr_fs_mount(MR_NULL, "/missing", "unknown", 0, MR_NULL),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("mkdir plain", mr_fs_mkdir("/plain"), 0);
    FS_EXPECT_EQ_INT("umount plain", mr_fs_umount("/plain"), -MR_ENOENT);
    ret = mr_fs_open(&file, "/regular", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create regular", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close regular", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mount regular",
                     mr_fs_mount(MR_NULL, "/regular", "ramfs", 0, MR_NULL),
                     -MR_ENOTDIR);

    /* Confirm a failed callback does not cover the mount-point */
    FS_EXPECT_EQ_INT("mkdir fail", mr_fs_mkdir("/fail"), 0);
    __fs_mount_fail_calls = 0;
    FS_EXPECT_EQ_INT("fail mount",
                     mr_fs_mount(MR_NULL, "/fail", "mountfail", 0, MR_NULL),
                     -MR_ENOMEM);
    FS_EXPECT_EQ_INT("fail mount callback", (mr_int64_t)__fs_mount_fail_calls,
                     1);
    fs_mount_stat_expect(__test_status, "/fail", 0);
    ret = mr_fs_open(&file, "/fail/uncovered", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create uncovered", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close uncovered", mr_fs_close(&file), 0);
    }
    fs_mount_stat_expect(__test_status, "/fail/uncovered", 0);

    /* Mount across a covered directory and walk mount boundaries */
    FS_EXPECT_EQ_INT("mkdir mount", mr_fs_mkdir("/mount"), 0);
    ret = mr_fs_open(&file, "/mount/covered", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create covered", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close covered", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mount nested root",
                     mr_fs_mount(MR_NULL, "/mount", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("repeat nested mount",
                     mr_fs_mount(MR_NULL, "/mount", "ramfs", 0, MR_NULL),
                     -MR_EBUSY);
    fs_mount_stat_expect(__test_status, "/mount/covered", -MR_ENOENT);
    FS_EXPECT_EQ_INT("mkdir nested", mr_fs_mkdir("/mount/nested"), 0);
    FS_EXPECT_EQ_INT("mount child",
                     mr_fs_mount(MR_NULL, "/mount/nested", "ramfs", 0, MR_NULL),
                     0);
    FS_EXPECT_EQ_INT("umount busy parent", mr_fs_umount("/mount"), -MR_EBUSY);
    FS_EXPECT_EQ_INT("chdir child", mr_fs_chdir("/mount/nested"), 0);
    fs_mount_cwd_expect(__test_status, "/mount/nested");
    FS_EXPECT_EQ_INT("chdir child parent", mr_fs_chdir(".."), 0);
    fs_mount_cwd_expect(__test_status, "/mount");
    FS_EXPECT_EQ_INT("chdir mount parent", mr_fs_chdir("./.."), 0);
    fs_mount_cwd_expect(__test_status, "/");
    FS_EXPECT_EQ_INT("umount child dot", mr_fs_umount("/mount/nested/."), 0);
    FS_EXPECT_EQ_INT("umount parent dot", mr_fs_umount("/mount/."), 0);
    fs_mount_stat_expect(__test_status, "/mount/covered", 0);

    /* Build a chroot hierarchy and retain the original context for cleanup */
    FS_EXPECT_EQ_INT("mkdir jail", mr_fs_mkdir("/jail"), 0);
    FS_EXPECT_EQ_INT("mkdir jail work", mr_fs_mkdir("/jail/work"), 0);
    FS_EXPECT_EQ_INT("mkdir outside", mr_fs_mkdir("/outside"), 0);
    ret = mr_fs_open(&file, "/jail/file", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create jail file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close jail file", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("chdir regular", mr_fs_chdir("/jail/file"), -MR_ENOTDIR);
    FS_EXPECT_EQ_INT("chroot regular", mr_fs_chroot("/jail/file"), -MR_ENOTDIR);
    FS_EXPECT_EQ_INT("chdir jail work", mr_fs_chdir("/jail/work"), 0);
    fs_mount_cwd_expect(__test_status, "/jail/work");
    FS_EXPECT_EQ_INT("chdir outside", mr_fs_chdir("/outside"), 0);

    /* Pin the original context before changing the namespace root */
    fs_struct = mr_fs_struct_current();
    saved_root = MR_NULL;
    saved_cwd = MR_NULL;
    if (!fs_struct) {
    } else {
        mask = mr_fs_struct_lock();
        saved_root = mr_dentry_get(fs_struct->root);
        saved_cwd = mr_dentry_get(fs_struct->cwd);
        mr_fs_struct_unlock(mask);
        if ((!saved_root) || (!saved_cwd)) {
        }
    }

    /* Constrain absolute paths and parent traversal below the chroot */
    if (saved_root && saved_cwd) {
        FS_EXPECT_EQ_INT("chdir jail work", mr_fs_chdir("/jail/work"), 0);
        FS_EXPECT_EQ_INT("chroot retain cwd", mr_fs_chroot("/jail"), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        FS_EXPECT_EQ_INT("chdir work parent", mr_fs_chdir(".."), 0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_restore_struct(mr_dentry_get(saved_root),
                                mr_dentry_get(saved_cwd));
        FS_EXPECT_EQ_INT("chdir outside again", mr_fs_chdir("/outside"), 0);
        FS_EXPECT_EQ_INT("chroot jail", mr_fs_chroot("/jail"), 0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_stat_expect(__test_status, "/work", 0);
        fs_mount_stat_expect(__test_status, "/outside", -MR_ENOENT);
        fs_mount_stat_expect(__test_status, "/../outside", -MR_ENOENT);
        FS_EXPECT_EQ_INT("chdir work", mr_fs_chdir("/work"), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        FS_EXPECT_EQ_INT("chdir work dot", mr_fs_chdir("."), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        FS_EXPECT_EQ_INT("chdir root parent", mr_fs_chdir("/.."), 0);
        fs_mount_cwd_expect(__test_status, "/");
        FS_EXPECT_EQ_INT("chroot work", mr_fs_chroot("/work"), 0);
        fs_mount_cwd_expect(__test_status, "/");
        FS_EXPECT_EQ_INT("chdir nested parent", mr_fs_chdir(".."), 0);
        fs_mount_cwd_expect(__test_status, "/");

        /* Restore the context before releasing the root filesystem */
        fs_mount_restore_struct(saved_root, saved_cwd);
        saved_root = MR_NULL;
        saved_cwd = MR_NULL;
    } else {
        if (saved_root) {
            mr_dentry_put(saved_root);
        }
        if (saved_cwd) {
            mr_dentry_put(saved_cwd);
        }
    }

    /* Restore root namespace state */
    FS_EXPECT_EQ_INT("chdir root", mr_fs_chdir("/"), 0);

    /* Unmount while the current directory is inside the mount */
    FS_EXPECT_EQ_INT("mkdir cwd mount", mr_fs_mkdir("/cwd-mnt"), 0);
    FS_EXPECT_EQ_INT("mount cwd",
                     mr_fs_mount(MR_NULL, "/cwd-mnt", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("chdir cwd mount", mr_fs_chdir("/cwd-mnt"), 0);
    FS_EXPECT_EQ_INT("umount cwd mount", mr_fs_umount("/cwd-mnt"), 0);
    {
        char detached[8];

        FS_EXPECT_EQ_INT("getcwd detached",
                         (mr_err_t)mr_fs_getcwd(detached, sizeof(detached)),
                         -MR_ENOENT);
    }
    FS_EXPECT_EQ_INT("chdir root after detach", mr_fs_chdir("/"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, umount_open) {
    mr_sblock_t *sb;
    mr_ssize_t io_ret;
    mr_file_t file;
    mr_stat_t stat;
    char buffer[8];
    mr_file_t dir;
    mr_err_t ret;

    /* Check umount open */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);

    /* Nested mount so root can stay free for other tests' assumptions */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount root", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create directory */
    FS_EXPECT_EQ_INT("mkdir nested", mr_fs_mkdir("/nested"), 0);
    FS_EXPECT_EQ_INT("mount nested",
                     mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);

    /* An open file blocks graceful unmount */
    ret = mr_fs_open(&file, "/nested/open-file", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create open-file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write open-file", mr_fs_write(&file, "data", 4), 4);

    /* Graceful unmount requires every file to be closed */
    FS_EXPECT_EQ_INT("umount nested open", mr_fs_umount("/nested"), -MR_EBUSY);

    /* The mount and open handle remain usable after the rejected request */
    FS_EXPECT_EQ_INT("path after busy umount",
                     fs_test_stat("/nested/open-file", &stat), 0);

    /* Get file status */
    FS_EXPECT_EQ_INT("stat open after busy umount", mr_fs_fstat(&file, &stat),
                     0);
    FS_EXPECT_EQ_INT("size after busy umount", stat.size, 4);
    FS_EXPECT_EQ_INT("seek after busy umount",
                     mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read after busy umount", io_ret, 4);
    if (io_ret == 4) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "data", 4), 0);
    }
    FS_EXPECT_EQ_INT("write after busy umount", mr_fs_write(&file, "!", 1), 1);
    FS_EXPECT_EQ_INT("close before umount", mr_fs_close(&file), 0);
    FS_EXPECT_EQ_INT("umount after close", mr_fs_umount("/nested"), 0);

    /* An open directory also blocks graceful unmount */
    FS_EXPECT_EQ_INT("remount nested",
                     mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("mkdir nested/d", mr_fs_mkdir("/nested/d"), 0);
    ret = mr_fs_open(&dir, "/nested/d", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("opendir nested/d", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("umount with opendir", mr_fs_umount("/nested"),
                         -MR_EBUSY);
        FS_EXPECT_EQ_INT("closedir before umount", mr_fs_close(&dir), 0);
        FS_EXPECT_EQ_INT("umount after closedir", mr_fs_umount("/nested"), 0);
    }

    /* Active op_cnt blocks umount of that super-block */
    FS_EXPECT_EQ_INT("remount for op_cnt",
                     mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);
    ret = mr_fs_open(&file, "/nested/hold", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create hold", ret, 0);
    if (ret == 0) {
        sb = file.inode ? file.inode->sb : MR_NULL;

        if (sb) {
            FS_EXPECT_EQ_INT("op enter", mr_sblock_op_enter(sb), 0);
            FS_EXPECT_EQ_INT("umount busy op", mr_fs_umount("/nested"),
                             -MR_EBUSY);
            mr_sblock_op_exit(sb);
            FS_EXPECT_EQ_INT("umount busy open", mr_fs_umount("/nested"),
                             -MR_EBUSY);
        }
        FS_EXPECT_EQ_INT("close hold", mr_fs_close(&file), 0);
        FS_EXPECT_EQ_INT("umount after op and close", mr_fs_umount("/nested"),
                         0);
    }
_exit:
    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount root", mr_fs_umount("/"), 0);
    return;
}

static void fs_mount_stat_type(volatile mr_uint32_t *__test_status,
                               const char *path, mr_err_t expected,
                               mr_inode_type_t type) {
    mr_stat_t stat;
    mr_err_t ret;

    ret = fs_test_stat(path, &stat);
    FS_EXPECT_EQ_INT(path, ret, expected);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(stat.type, type);
    }
    return;
}

MR_TEST(fs, core_mount_dots) {
    mr_file_t file;
    mr_err_t ret;

    /* Check mounted dot entries */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Mount through a normalized absolute path */
    FS_EXPECT_EQ_INT("mkdir mnt0", mr_fs_mkdir("/mnt0"), 0);
    FS_EXPECT_EQ_INT(
        "mount via dots",
        mr_fs_mount(MR_NULL, "/./mnt0/../mnt0", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("repeat mount",
                     mr_fs_mount(MR_NULL, "/mnt0", "ramfs", 0, MR_NULL),
                     -MR_EBUSY);

    /* Populate the first mount and stack a second one inside it */
    ret = mr_fs_open(&file, "/mnt0/inside", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create inside", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close inside", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mkdir inner", mr_fs_mkdir("/mnt0/inner"), 0);
    FS_EXPECT_EQ_INT("mount inner dots",
                     mr_fs_mount(MR_NULL, "/mnt0/./inner", "ramfs", 0, MR_NULL),
                     0);
    ret = mr_fs_open(&file, "/mnt0/inner/deep", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create deep", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close deep", mr_fs_close(&file), 0);
    }

    /* Unmount the child through a trailing slash path */
    FS_EXPECT_EQ_INT("umount inner trailing slash",
                     mr_fs_umount("/mnt0/inner/"), 0);
    fs_mount_stat_type(__test_status, "/mnt0/inside", 0, MR_INODE_REG);

    /* Unmount the parent through the mount-point path */
    FS_EXPECT_EQ_INT("umount parent", mr_fs_umount("/mnt0"), 0);
    fs_mount_stat_type(__test_status, "/mnt0/inside", -MR_ENOENT, MR_INODE_REG);

    /* Clean up */
    FS_EXPECT_EQ_INT("rmdir mnt0", mr_fs_rmdir("/mnt0"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_mount_chain_teardown) {
    mr_ssize_t io_ret;
    mr_file_t file;
    mr_stat_t stat;
    char buffer[8];
    mr_err_t ret;

    /* Unmount nested file systems */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Build a two-level mount chain */
    FS_EXPECT_EQ_INT("mkdir m1", mr_fs_mkdir("/m1"), 0);
    FS_EXPECT_EQ_INT("mount m1",
                     mr_fs_mount(MR_NULL, "/m1", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("mkdir m2", mr_fs_mkdir("/m1/m2"), 0);
    FS_EXPECT_EQ_INT("mount m2",
                     mr_fs_mount(MR_NULL, "/m1/m2", "ramfs", 0, MR_NULL), 0);

    /* Keep a file open inside the deepest mount */
    ret = mr_fs_open(&file, "/m1/m2/f", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create f", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write f", mr_fs_write(&file, "V", 1), 1);

    /* Graceful unmount rejects open files and parent mounts with children */
    FS_EXPECT_EQ_INT("umount m2 with open file", mr_fs_umount("/m1/m2"),
                     -MR_EBUSY);
    FS_EXPECT_EQ_INT("umount m1 with child mount", mr_fs_umount("/m1"),
                     -MR_EBUSY);

    /* Rejected unmounts leave the handle and mount chain usable */
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat file after busy umount", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("file size after busy umount", stat.size, 1);
    }
    FS_EXPECT_EQ_INT("seek file after busy umount",
                     mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read file after busy umount", io_ret, 1);
    if (io_ret == 1) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], 'V');
    }
    FS_EXPECT_EQ_INT("close open file", mr_fs_close(&file), 0);

    /* Closed mounts tear down bottom-up */
    FS_EXPECT_EQ_INT("umount m2 after close", mr_fs_umount("/m1/m2"), 0);
    FS_EXPECT_EQ_INT("umount m1 after child", mr_fs_umount("/m1"), 0);

    /* The covered directory is visible and empty again */
    fs_mount_stat_type(__test_status, "/m1", 0, MR_INODE_DIR);
    FS_EXPECT_EQ_INT("rmdir m1", mr_fs_rmdir("/m1"), 0);
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close file cleanup", mr_fs_close(&file), 0);
    }

    /* Best-effort teardown so a failure never blocks the root unmount */
    mr_fs_umount("/m1/m2");
    mr_fs_umount("/m1");
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, media_detach) {
    mr_file_t file;
    mr_stat_t stat;
    char buffer[4];
    mr_err_t ret;

    /* Check media detach */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount an independent child file system */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount root", ret, 0);
    if (ret != 0) {
        return;
    }
    FS_EXPECT_EQ_INT("mkdir media", mr_fs_mkdir("/media"), 0);
    FS_EXPECT_EQ_INT("mount media",
                     mr_fs_mount(MR_NULL, "/media", "ramfs", 0, MR_NULL), 0);

    /* Keep a handle alive while the child mount disappears */
    ret = mr_fs_open(&file, "/media/live", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("open live file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write live file", mr_fs_write(&file, "ok", 2), 2);

    /* Media loss hides the child mount and invalidates existing handles */
    FS_EXPECT_EQ_INT("detach media", mr_fs_media_detach("/media"), 0);
    FS_EXPECT_EQ_INT("hidden child content", fs_test_stat("/media/live", &stat),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("offline fstat", mr_fs_fstat(&file, &stat), -MR_ENODEV);
    FS_EXPECT_EQ_INT("offline read", mr_fs_read(&file, buffer, sizeof(buffer)),
                     -MR_ENODEV);
    FS_EXPECT_EQ_INT("offline write", mr_fs_write(&file, "!", 1), -MR_ENODEV);
    FS_EXPECT_EQ_INT("offline close", mr_fs_close(&file), -MR_ENODEV);
    FS_EXPECT_EQ_INT("detached mount absent", mr_fs_umount("/media"),
                     -MR_ENOENT);
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close remaining file", mr_fs_close(&file),
                         -MR_ENODEV);
    }
    FS_EXPECT_EQ_INT("umount root", mr_fs_umount("/"), 0);
}
#endif /* defined(MR_USE_FS_RAMFS) */
#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) */
