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

static void fs_mount_expect(volatile mr_uint32_t *__test_status,
                            const char *name, mr_int64_t actual,
                            mr_int64_t expected) {
    MR_IGNORE(name);

    MR_TEST_EXPECT_EQ_INT(actual, expected);
}

static void fs_mount_register(volatile mr_uint32_t *__test_status,
                              const char *name, mr_file_system_t *fs) {
    mr_err_t ret;

    /* Reuse the test-owned registration on repeated test runs */
    ret = mr_file_system_register(fs);
    if ((ret == -MR_EEXIST) && (mr_file_system_find(fs->name) == fs)) {
        ret = 0;
    }
    fs_mount_expect(__test_status, name, ret, 0);
}

static void fs_mount_stat_expect(volatile mr_uint32_t *__test_status,
                                 const char *path, mr_err_t expected) {
    mr_stat_t stat;

    fs_mount_expect(__test_status, path, fs_test_stat(path, &stat), expected);
}

static void fs_mount_cwd_expect(volatile mr_uint32_t *__test_status,
                                const char *expected) {
    char cwd[MR_CFG_FS_PATH_LEN];
    mr_ssize_t ret;

    /* Get current directory */
    ret = mr_fs_getcwd(cwd, sizeof(cwd));
    fs_mount_expect(__test_status, "getcwd length", ret,
                    (mr_int64_t)mr_strlen(expected));
    if ((ret >= 0) && (mr_strcmp(cwd, expected) != 0)) {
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
    fs_mount_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Check mount request validation */
    fs_mount_expect(__test_status, "repeat root mount",
                    mr_fs_mount(MR_NULL, "/", "ramfs", 0, MR_NULL), -MR_EBUSY);
    fs_mount_expect(__test_status, "unknown filesystem",
                    mr_fs_mount(MR_NULL, "/missing", "unknown", 0, MR_NULL),
                    -MR_ENOENT);
    fs_mount_expect(__test_status, "mkdir plain", mr_fs_mkdir("/plain"), 0);
    fs_mount_expect(__test_status, "umount plain", mr_fs_umount("/plain"),
                    -MR_ENOENT);
    ret = mr_fs_open(&file, "/regular", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create regular", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close regular", mr_fs_close(&file), 0);
    }
    fs_mount_expect(__test_status, "mount regular",
                    mr_fs_mount(MR_NULL, "/regular", "ramfs", 0, MR_NULL),
                    -MR_ENOTDIR);

    /* Confirm a failed callback does not cover the mount-point */
    fs_mount_expect(__test_status, "mkdir fail", mr_fs_mkdir("/fail"), 0);
    __fs_mount_fail_calls = 0;
    fs_mount_expect(__test_status, "fail mount",
                    mr_fs_mount(MR_NULL, "/fail", "mountfail", 0, MR_NULL),
                    -MR_ENOMEM);
    fs_mount_expect(__test_status, "fail mount callback",
                    (mr_int64_t)__fs_mount_fail_calls, 1);
    fs_mount_stat_expect(__test_status, "/fail", 0);
    ret = mr_fs_open(&file, "/fail/uncovered", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create uncovered", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close uncovered", mr_fs_close(&file),
                        0);
    }
    fs_mount_stat_expect(__test_status, "/fail/uncovered", 0);

    /* Mount across a covered directory and walk mount boundaries */
    fs_mount_expect(__test_status, "mkdir mount", mr_fs_mkdir("/mount"), 0);
    ret = mr_fs_open(&file, "/mount/covered", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create covered", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close covered", mr_fs_close(&file), 0);
    }
    fs_mount_expect(__test_status, "mount nested root",
                    mr_fs_mount(MR_NULL, "/mount", "ramfs", 0, MR_NULL), 0);
    fs_mount_expect(__test_status, "repeat nested mount",
                    mr_fs_mount(MR_NULL, "/mount", "ramfs", 0, MR_NULL),
                    -MR_EBUSY);
    fs_mount_stat_expect(__test_status, "/mount/covered", -MR_ENOENT);
    fs_mount_expect(__test_status, "mkdir nested", mr_fs_mkdir("/mount/nested"),
                    0);
    fs_mount_expect(__test_status, "mount child",
                    mr_fs_mount(MR_NULL, "/mount/nested", "ramfs", 0, MR_NULL),
                    0);
    fs_mount_expect(__test_status, "umount busy parent", mr_fs_umount("/mount"),
                    -MR_EBUSY);
    fs_mount_expect(__test_status, "chdir child", mr_fs_chdir("/mount/nested"),
                    0);
    fs_mount_cwd_expect(__test_status, "/mount/nested");
    fs_mount_expect(__test_status, "chdir child parent", mr_fs_chdir(".."), 0);
    fs_mount_cwd_expect(__test_status, "/mount");
    fs_mount_expect(__test_status, "chdir mount parent", mr_fs_chdir("./.."),
                    0);
    fs_mount_cwd_expect(__test_status, "/");
    fs_mount_expect(__test_status, "umount child dot",
                    mr_fs_umount("/mount/nested/."), 0);
    fs_mount_expect(__test_status, "umount parent dot",
                    mr_fs_umount("/mount/."), 0);
    fs_mount_stat_expect(__test_status, "/mount/covered", 0);

    /* Build a chroot hierarchy and retain the original context for cleanup */
    fs_mount_expect(__test_status, "mkdir jail", mr_fs_mkdir("/jail"), 0);
    fs_mount_expect(__test_status, "mkdir jail work", mr_fs_mkdir("/jail/work"),
                    0);
    fs_mount_expect(__test_status, "mkdir outside", mr_fs_mkdir("/outside"), 0);
    ret = mr_fs_open(&file, "/jail/file", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create jail file", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close jail file", mr_fs_close(&file),
                        0);
    }
    fs_mount_expect(__test_status, "chdir regular", mr_fs_chdir("/jail/file"),
                    -MR_ENOTDIR);
    fs_mount_expect(__test_status, "chroot regular", mr_fs_chroot("/jail/file"),
                    -MR_ENOTDIR);
    fs_mount_expect(__test_status, "chdir jail work", mr_fs_chdir("/jail/work"),
                    0);
    fs_mount_cwd_expect(__test_status, "/jail/work");
    fs_mount_expect(__test_status, "chdir outside", mr_fs_chdir("/outside"), 0);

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
        fs_mount_expect(__test_status, "chdir jail work",
                        mr_fs_chdir("/jail/work"), 0);
        fs_mount_expect(__test_status, "chroot retain cwd",
                        mr_fs_chroot("/jail"), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        fs_mount_expect(__test_status, "chdir work parent", mr_fs_chdir(".."),
                        0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_restore_struct(mr_dentry_get(saved_root),
                                mr_dentry_get(saved_cwd));
        fs_mount_expect(__test_status, "chdir outside again",
                        mr_fs_chdir("/outside"), 0);
        fs_mount_expect(__test_status, "chroot jail", mr_fs_chroot("/jail"), 0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_stat_expect(__test_status, "/work", 0);
        fs_mount_stat_expect(__test_status, "/outside", -MR_ENOENT);
        fs_mount_stat_expect(__test_status, "/../outside", -MR_ENOENT);
        fs_mount_expect(__test_status, "chdir work", mr_fs_chdir("/work"), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        fs_mount_expect(__test_status, "chdir work dot", mr_fs_chdir("."), 0);
        fs_mount_cwd_expect(__test_status, "/work");
        fs_mount_expect(__test_status, "chdir root parent", mr_fs_chdir("/.."),
                        0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_expect(__test_status, "chroot work", mr_fs_chroot("/work"), 0);
        fs_mount_cwd_expect(__test_status, "/");
        fs_mount_expect(__test_status, "chdir nested parent", mr_fs_chdir(".."),
                        0);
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
    fs_mount_expect(__test_status, "chdir root", mr_fs_chdir("/"), 0);

    /* Unmount while the current directory is inside the mount */
    fs_mount_expect(__test_status, "mkdir cwd mount", mr_fs_mkdir("/cwd-mnt"),
                    0);
    fs_mount_expect(__test_status, "mount cwd",
                    mr_fs_mount(MR_NULL, "/cwd-mnt", "ramfs", 0, MR_NULL), 0);
    fs_mount_expect(__test_status, "chdir cwd mount", mr_fs_chdir("/cwd-mnt"),
                    0);
    fs_mount_expect(__test_status, "umount cwd mount", mr_fs_umount("/cwd-mnt"),
                    0);
    {
        char detached[8];

        fs_mount_expect(__test_status, "getcwd detached",
                        (mr_err_t)mr_fs_getcwd(detached, sizeof(detached)),
                        -MR_ENOENT);
    }
    fs_mount_expect(__test_status, "chdir root after detach", mr_fs_chdir("/"),
                    0);
    fs_mount_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    fs_mount_expect(__test_status, "mount root", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create directory */
    fs_mount_expect(__test_status, "mkdir nested", mr_fs_mkdir("/nested"), 0);
    fs_mount_expect(__test_status, "mount nested",
                    mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);

    /* An open file blocks graceful unmount */
    ret = mr_fs_open(&file, "/nested/open-file", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create open-file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    fs_mount_expect(__test_status, "write open-file",
                    mr_fs_write(&file, "data", 4), 4);

    /* Graceful unmount requires every file to be closed */
    fs_mount_expect(__test_status, "umount nested open",
                    mr_fs_umount("/nested"), -MR_EBUSY);

    /* The mount and open handle remain usable after the rejected request */
    fs_mount_expect(__test_status, "path after busy umount",
                    fs_test_stat("/nested/open-file", &stat), 0);

    /* Get file status */
    fs_mount_expect(__test_status, "stat open after busy umount",
                    mr_fs_fstat(&file, &stat), 0);
    fs_mount_expect(__test_status, "size after busy umount", stat.size, 4);
    fs_mount_expect(__test_status, "seek after busy umount",
                    mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    fs_mount_expect(__test_status, "read after busy umount", io_ret, 4);
    if ((io_ret == 4) && (mr_memcmp(buffer, "data", 4) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "data", 4), 0);
    }
    fs_mount_expect(__test_status, "write after busy umount",
                    mr_fs_write(&file, "!", 1), 1);
    fs_mount_expect(__test_status, "close before umount", mr_fs_close(&file),
                    0);
    fs_mount_expect(__test_status, "umount after close",
                    mr_fs_umount("/nested"), 0);

    /* An open directory also blocks graceful unmount */
    fs_mount_expect(__test_status, "remount nested",
                    mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);
    fs_mount_expect(__test_status, "mkdir nested/d", mr_fs_mkdir("/nested/d"),
                    0);
    ret = mr_fs_open(&dir, "/nested/d", MR_O_RDONLY | MR_O_DIRECTORY);
    fs_mount_expect(__test_status, "opendir nested/d", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "umount with opendir",
                        mr_fs_umount("/nested"), -MR_EBUSY);
        fs_mount_expect(__test_status, "closedir before umount",
                        mr_fs_close(&dir), 0);
        fs_mount_expect(__test_status, "umount after closedir",
                        mr_fs_umount("/nested"), 0);
    }

    /* Active op_cnt blocks umount of that super-block */
    fs_mount_expect(__test_status, "remount for op_cnt",
                    mr_fs_mount(MR_NULL, "/nested", "ramfs", 0, MR_NULL), 0);
    ret = mr_fs_open(&file, "/nested/hold", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create hold", ret, 0);
    if (ret == 0) {
        sb = file.inode ? file.inode->sb : MR_NULL;

        if (sb) {
            fs_mount_expect(__test_status, "op enter", mr_sblock_op_enter(sb),
                            0);
            fs_mount_expect(__test_status, "umount busy op",
                            mr_fs_umount("/nested"), -MR_EBUSY);
            mr_sblock_op_exit(sb);
            fs_mount_expect(__test_status, "umount busy open",
                            mr_fs_umount("/nested"), -MR_EBUSY);
        }
        fs_mount_expect(__test_status, "close hold", mr_fs_close(&file), 0);
        fs_mount_expect(__test_status, "umount after op and close",
                        mr_fs_umount("/nested"), 0);
    }
_exit:
    /* Unmount file system */
    fs_mount_expect(__test_status, "umount root", mr_fs_umount("/"), 0);
    return;
}

static void fs_mount_stat_type(volatile mr_uint32_t *__test_status,
                               const char *path, mr_err_t expected,
                               mr_inode_type_t type) {
    mr_stat_t stat;
    mr_err_t ret;

    ret = fs_test_stat(path, &stat);
    fs_mount_expect(__test_status, path, ret, expected);
    if ((ret == 0) && (stat.type != type)) {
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
    fs_mount_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Mount through a normalized absolute path */
    fs_mount_expect(__test_status, "mkdir mnt0", mr_fs_mkdir("/mnt0"), 0);
    fs_mount_expect(
        __test_status, "mount via dots",
        mr_fs_mount(MR_NULL, "/./mnt0/../mnt0", "ramfs", 0, MR_NULL), 0);
    fs_mount_expect(__test_status, "repeat mount",
                    mr_fs_mount(MR_NULL, "/mnt0", "ramfs", 0, MR_NULL),
                    -MR_EBUSY);

    /* Populate the first mount and stack a second one inside it */
    ret = mr_fs_open(&file, "/mnt0/inside", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create inside", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close inside", mr_fs_close(&file), 0);
    }
    fs_mount_expect(__test_status, "mkdir inner", mr_fs_mkdir("/mnt0/inner"),
                    0);
    fs_mount_expect(__test_status, "mount inner dots",
                    mr_fs_mount(MR_NULL, "/mnt0/./inner", "ramfs", 0, MR_NULL),
                    0);
    ret = mr_fs_open(&file, "/mnt0/inner/deep", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create deep", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "close deep", mr_fs_close(&file), 0);
    }

    /* Unmount the child through a trailing slash path */
    fs_mount_expect(__test_status, "umount inner trailing slash",
                    mr_fs_umount("/mnt0/inner/"), 0);
    fs_mount_stat_type(__test_status, "/mnt0/inside", 0, MR_INODE_REG);

    /* Unmount the parent through the mount-point path */
    fs_mount_expect(__test_status, "umount parent", mr_fs_umount("/mnt0"), 0);
    fs_mount_stat_type(__test_status, "/mnt0/inside", -MR_ENOENT, MR_INODE_REG);

    /* Clean up */
    fs_mount_expect(__test_status, "rmdir mnt0", mr_fs_rmdir("/mnt0"), 0);
    fs_mount_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    fs_mount_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Build a two-level mount chain */
    fs_mount_expect(__test_status, "mkdir m1", mr_fs_mkdir("/m1"), 0);
    fs_mount_expect(__test_status, "mount m1",
                    mr_fs_mount(MR_NULL, "/m1", "ramfs", 0, MR_NULL), 0);
    fs_mount_expect(__test_status, "mkdir m2", mr_fs_mkdir("/m1/m2"), 0);
    fs_mount_expect(__test_status, "mount m2",
                    mr_fs_mount(MR_NULL, "/m1/m2", "ramfs", 0, MR_NULL), 0);

    /* Keep a file open inside the deepest mount */
    ret = mr_fs_open(&file, "/m1/m2/f", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "create f", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    fs_mount_expect(__test_status, "write f", mr_fs_write(&file, "V", 1), 1);

    /* Graceful unmount rejects open files and parent mounts with children */
    fs_mount_expect(__test_status, "umount m2 with open file",
                    mr_fs_umount("/m1/m2"), -MR_EBUSY);
    fs_mount_expect(__test_status, "umount m1 with child mount",
                    mr_fs_umount("/m1"), -MR_EBUSY);

    /* Rejected unmounts leave the handle and mount chain usable */
    ret = mr_fs_fstat(&file, &stat);
    fs_mount_expect(__test_status, "stat file after busy umount", ret, 0);
    if (ret == 0) {
        fs_mount_expect(__test_status, "file size after busy umount", stat.size,
                        1);
    }
    fs_mount_expect(__test_status, "seek file after busy umount",
                    mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    fs_mount_expect(__test_status, "read file after busy umount", io_ret, 1);
    if ((io_ret == 1) && (buffer[0] != 'V')) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], 'V');
    }
    fs_mount_expect(__test_status, "close open file", mr_fs_close(&file), 0);

    /* Closed mounts tear down bottom-up */
    fs_mount_expect(__test_status, "umount m2 after close",
                    mr_fs_umount("/m1/m2"), 0);
    fs_mount_expect(__test_status, "umount m1 after child", mr_fs_umount("/m1"),
                    0);

    /* The covered directory is visible and empty again */
    fs_mount_stat_type(__test_status, "/m1", 0, MR_INODE_DIR);
    fs_mount_expect(__test_status, "rmdir m1", mr_fs_rmdir("/m1"), 0);
_exit:
    /* Close file */
    if (file.inode) {
        fs_mount_expect(__test_status, "close file cleanup", mr_fs_close(&file),
                        0);
    }

    /* Best-effort teardown so a failure never blocks the root unmount */
    mr_fs_umount("/m1/m2");
    mr_fs_umount("/m1");
    fs_mount_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    fs_mount_expect(__test_status, "mount root", ret, 0);
    if (ret != 0) {
        return;
    }
    fs_mount_expect(__test_status, "mkdir media", mr_fs_mkdir("/media"), 0);
    fs_mount_expect(__test_status, "mount media",
                    mr_fs_mount(MR_NULL, "/media", "ramfs", 0, MR_NULL), 0);

    /* Keep a handle alive while the child mount disappears */
    ret = mr_fs_open(&file, "/media/live", MR_O_RDWR | MR_O_CREAT);
    fs_mount_expect(__test_status, "open live file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    fs_mount_expect(__test_status, "write live file",
                    mr_fs_write(&file, "ok", 2), 2);

    /* Media loss hides the child mount and invalidates existing handles */
    fs_mount_expect(__test_status, "detach media", mr_fs_media_detach("/media"),
                    0);
    fs_mount_expect(__test_status, "hidden child content",
                    fs_test_stat("/media/live", &stat), -MR_ENOENT);
    fs_mount_expect(__test_status, "offline fstat", mr_fs_fstat(&file, &stat),
                    -MR_ENODEV);
    fs_mount_expect(__test_status, "offline read",
                    mr_fs_read(&file, buffer, sizeof(buffer)), -MR_ENODEV);
    fs_mount_expect(__test_status, "offline write", mr_fs_write(&file, "!", 1),
                    -MR_ENODEV);
    fs_mount_expect(__test_status, "offline close", mr_fs_close(&file),
                    -MR_ENODEV);
    fs_mount_expect(__test_status, "detached mount absent",
                    mr_fs_umount("/media"), -MR_ENOENT);
_exit:
    /* Close file */
    if (file.inode) {
        fs_mount_expect(__test_status, "close remaining file",
                        mr_fs_close(&file), -MR_ENODEV);
    }
    fs_mount_expect(__test_status, "umount root", mr_fs_umount("/"), 0);
}
#endif /* defined(MR_USE_FS_RAMFS) */
#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) */
