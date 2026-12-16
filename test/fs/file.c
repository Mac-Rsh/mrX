/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-07-13        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_FS)
#include <mrX.h>
#include "expect.h"
#include <mrX/test/fs/fs_test.h>

#if defined(MR_USE_FS_RAMFS)
static void fs_file_data_expect(volatile mr_uint32_t *__test_status,
                                const char *name, const char *expected,
                                mr_size_t size) {
    char buffer[16];
    mr_file_t file;
    mr_ssize_t ret;

    file = (mr_file_t)MR_FILE_INIT(file);

    /* Read file data */
    ret = mr_fs_open(&file, "/file", MR_O_RDONLY);
    FS_EXPECT_EQ_INT(name, ret, 0);
    if (ret != 0) {
        return;
    }
    ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT(name, ret, (mr_ssize_t)size);
    if (ret == (mr_ssize_t)size) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, expected, size), 0);
    }
    FS_EXPECT_EQ_INT(name, mr_fs_read(&file, buffer, sizeof(buffer)), 0);
    FS_EXPECT_EQ_INT(name, mr_fs_close(&file), 0);
    return;
}

MR_TEST(fs, file) {
    mr_file_t initialized_file;
    mr_file_t append_file;
    mr_file_t other_file;
    mr_ssize_t io_ret;
    mr_stat_t stat;
    char buffer[4];
    mr_err_t ret;

    /* Check file operations */
    append_file = (mr_file_t)MR_FILE_INIT(append_file);
    other_file = (mr_file_t){0};

    /* Mount RAMFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("file mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Initialize a file handle with both supported interfaces */
    mr_file_init(&initialized_file);
    FS_EXPECT_EQ_INT("close function-initialized file",
                     mr_fs_close(&initialized_file), -MR_EBADF);
    FS_EXPECT_EQ_INT("close initialized file", mr_fs_close(&append_file),
                     -MR_EBADF);

    /* Seed file */
    ret = mr_fs_open(&other_file, "/file", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("open seed file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("reject already open file",
                         mr_fs_open(&other_file, "/file", MR_O_RDONLY),
                         -MR_EBUSY);
        FS_EXPECT_EQ_INT("write seed file", mr_fs_write(&other_file, "ab", 2),
                         2);
        FS_EXPECT_EQ_INT("close seed file", mr_fs_close(&other_file), 0);
        FS_EXPECT_EQ_INT("double close seed file", mr_fs_close(&other_file),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("reopen seed file",
                         mr_fs_open(&other_file, "/file", MR_O_RDONLY), 0);
        FS_EXPECT_EQ_INT("close reopened seed file", mr_fs_close(&other_file),
                         0);
        mr_file_init(&other_file);
        FS_EXPECT_EQ_INT("close reinitialized file", mr_fs_close(&other_file),
                         -MR_EBADF);
    }

    /* Append after seeking away from EOF */
    ret = mr_fs_open(&append_file, "/file", MR_O_RDWR | MR_O_APPEND);
    FS_EXPECT_EQ_INT("open append file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("seek append file",
                     mr_fs_lseek(&append_file, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("write append file", mr_fs_write(&append_file, "c", 1), 1);
    fs_file_data_expect(__test_status, "append after seek", "abc", 3);
    FS_EXPECT_EQ_INT("seek before zero append",
                     mr_fs_lseek(&append_file, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("zero-length append", mr_fs_write(&append_file, "z", 0),
                     0);
    FS_EXPECT_EQ_INT("position after zero append",
                     mr_fs_lseek(&append_file, 0, MR_SEEK_CUR), 0);

    /* Append after another handle truncates the file */
    ret = mr_fs_open(&other_file, "/file", MR_O_WRONLY | MR_O_TRUNC);
    FS_EXPECT_EQ_INT("open truncate file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close truncate file", mr_fs_close(&other_file), 0);
    }
    FS_EXPECT_EQ_INT("seek past truncated file",
                     mr_fs_lseek(&append_file, 7, MR_SEEK_SET), 7);
    FS_EXPECT_EQ_INT("append after truncate", mr_fs_write(&append_file, "d", 1),
                     1);
    fs_file_data_expect(__test_status, "append truncated file", "d", 1);

    /* Append after another handle extends the file */
    ret = mr_fs_open(&other_file, "/file", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open extending file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("seek extending file",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_END), 1);
        FS_EXPECT_EQ_INT("extend file", mr_fs_write(&other_file, "e", 1), 1);
        FS_EXPECT_EQ_INT("close extending file", mr_fs_close(&other_file), 0);
    }
    FS_EXPECT_EQ_INT("reset append position",
                     mr_fs_lseek(&append_file, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("append after extend", mr_fs_write(&append_file, "f", 1),
                     1);
    fs_file_data_expect(__test_status, "append extended file", "def", 3);

    /* Preserve normal positioned writes */
    ret = mr_fs_open(&other_file, "/file", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open positioned file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("seek positioned file",
                         mr_fs_lseek(&other_file, 1, MR_SEEK_SET), 1);
        FS_EXPECT_EQ_INT("write positioned file",
                         mr_fs_write(&other_file, "X", 1), 1);
        FS_EXPECT_EQ_INT("close positioned file", mr_fs_close(&other_file), 0);
    }
    fs_file_data_expect(__test_status, "positioned write", "dXf", 3);

    /* Reject seek and write overflow without changing state */
    ret = mr_fs_open(&other_file, "/file", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open range file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("seek maximum position",
                         mr_fs_lseek(&other_file, MR_INT64_MAX, MR_SEEK_SET),
                         MR_INT64_MAX);
        FS_EXPECT_EQ_INT("reject seek overflow",
                         mr_fs_lseek(&other_file, 1, MR_SEEK_CUR), -MR_ERANGE);
        FS_EXPECT_EQ_INT("position after seek overflow",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_CUR),
                         MR_INT64_MAX);
        FS_EXPECT_EQ_INT("seek down from maximum",
                         mr_fs_lseek(&other_file, -1, MR_SEEK_CUR),
                         MR_INT64_MAX - 1);
        FS_EXPECT_EQ_INT("restore maximum position",
                         mr_fs_lseek(&other_file, MR_INT64_MAX, MR_SEEK_SET),
                         MR_INT64_MAX);
        FS_EXPECT_EQ_INT("reject write overflow",
                         mr_fs_write(&other_file, "Y", 1), -MR_ERANGE);
        FS_EXPECT_EQ_INT("position after write overflow",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_CUR),
                         MR_INT64_MAX);

        /* A representable negative result is rejected */
        FS_EXPECT_EQ_INT("reset range position",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_SET), 0);
        FS_EXPECT_EQ_INT(
            "reject negative position",
            mr_fs_lseek(&other_file, -MR_INT64_MAX - 1, MR_SEEK_CUR),
            -MR_EINVAL);
        FS_EXPECT_EQ_INT("position after negative seek",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_CUR), 0);
        FS_EXPECT_EQ_INT("close range file", mr_fs_close(&other_file), 0);
    }
    fs_file_data_expect(__test_status, "data after range errors", "dXf", 3);

    /* Close append file */
    FS_EXPECT_EQ_INT("close append file", mr_fs_close(&append_file), 0);

    /* Reject closed file operations */
    FS_EXPECT_EQ_INT("stat closed file", mr_fs_fstat(&other_file, &stat),
                     -MR_EBADF);
    FS_EXPECT_EQ_INT("unlink missing path", mr_fs_unlink("/closed"),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("rename missing path", mr_fs_rename("/closed", "/renamed"),
                     -MR_ENOENT);

    /* Keep an open file across rename and unlink */
    ret = mr_fs_open(&other_file, "/file", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open namespace file", ret, 0);
    if (ret == 0) {
        ret = mr_fs_fstat(&other_file, &stat);
        FS_EXPECT_EQ_INT("stat namespace file", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("namespace file type", stat.type, MR_INODE_REG);
            FS_EXPECT_EQ_INT("namespace file size", stat.size, 3);
        }

        FS_EXPECT_EQ_INT("rename open file by path",
                         mr_fs_rename("/file", "/file-path-renamed"), 0);
        FS_EXPECT_EQ_INT("stat after path rename",
                         mr_fs_fstat(&other_file, &stat), 0);
        FS_EXPECT_EQ_INT(
            "rename open file again",
            mr_fs_rename("/file-path-renamed", "/file-handle-renamed"), 0);
        FS_EXPECT_EQ_INT("old path absent",
                         fs_test_stat("/file-path-renamed", &stat), -MR_ENOENT);
        FS_EXPECT_EQ_INT("new path present",
                         fs_test_stat("/file-handle-renamed", &stat), 0);

        FS_EXPECT_EQ_INT("unlink open file",
                         mr_fs_unlink("/file-handle-renamed"), 0);
        FS_EXPECT_EQ_INT("unlinked path absent",
                         fs_test_stat("/file-handle-renamed", &stat),
                         -MR_ENOENT);
        ret = mr_fs_fstat(&other_file, &stat);
        FS_EXPECT_EQ_INT("stat unlinked file", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("unlinked file size", stat.size, 3);
        }

        FS_EXPECT_EQ_INT("seek unlinked file",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_SET), 0);
        io_ret = mr_fs_read(&other_file, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read unlinked file", io_ret, 3);
        if (io_ret == 3) {
            MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "dXf", 3), 0);
        }
        FS_EXPECT_EQ_INT("seek unlinked file end",
                         mr_fs_lseek(&other_file, 0, MR_SEEK_END), 3);
        FS_EXPECT_EQ_INT("write unlinked file",
                         mr_fs_write(&other_file, "!", 1), 1);
        ret = mr_fs_fstat(&other_file, &stat);
        FS_EXPECT_EQ_INT("stat extended unlinked file", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("extended unlinked file size", stat.size, 4);
        }
        FS_EXPECT_EQ_INT("repeat unlink open file",
                         mr_fs_unlink("/file-handle-renamed"), -MR_ENOENT);
        FS_EXPECT_EQ_INT("rename unlinked file",
                         mr_fs_rename("/file-handle-renamed", "/file-restored"),
                         -MR_ENOENT);
        FS_EXPECT_EQ_INT("close unlinked file", mr_fs_close(&other_file), 0);
    }

    /* Keep an open file after path unlink */
    ret = mr_fs_open(&other_file, "/path-unlink", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("open path unlink file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("unlink open file by path",
                         mr_fs_unlink("/path-unlink"), 0);
        FS_EXPECT_EQ_INT("path unlinked file absent",
                         fs_test_stat("/path-unlink", &stat), -MR_ENOENT);
        ret = mr_fs_fstat(&other_file, &stat);
        FS_EXPECT_EQ_INT("stat path unlinked file", ret, 0);
        FS_EXPECT_EQ_INT("close path unlinked file", mr_fs_close(&other_file),
                         0);
    }

    /* Exercise direct path metadata operations without opening a handle */
    ret = mr_fs_open(&other_file, "/path-api", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create path api file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close path api file", mr_fs_close(&other_file), 0);
    }
    FS_EXPECT_EQ_INT("stat path api file", fs_test_stat("/path-api", &stat), 0);
    FS_EXPECT_EQ_INT("rename path api file",
                     mr_fs_rename("/path-api", "/path-api-renamed"), 0);
    FS_EXPECT_EQ_INT("old path api name absent",
                     fs_test_stat("/path-api", &stat), -MR_ENOENT);
    FS_EXPECT_EQ_INT("renamed path api name present",
                     fs_test_stat("/path-api-renamed", &stat), 0);
    FS_EXPECT_EQ_INT("unlink path api file", mr_fs_unlink("/path-api-renamed"),
                     0);
    FS_EXPECT_EQ_INT("path api file absent",
                     fs_test_stat("/path-api-renamed", &stat), -MR_ENOENT);
_exit:
    /* Unmount RAMFS */
    FS_EXPECT_EQ_INT("file umount ramfs", mr_fs_umount("/"), 0);
    return;
}

/* Test: file handle helper interfaces without a mounted file-system */

/* File operations on a mounted RamFS. */

static void dir_stat_expect(volatile mr_uint32_t *__test_status,
                            const char *path, mr_err_t expected) {
    mr_stat_t stat;

    FS_EXPECT_EQ_INT(path, fs_test_stat(path, &stat), expected);
}

MR_TEST(fs, dir_policy) {
    mr_dirent_t dirent;
    mr_bool_t found_x;
    mr_bool_t found_y;
    mr_file_t file;
    mr_file_t dir;
    mr_err_t ret;

    /* Check dir policy */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);
    found_x = MR_FALSE;
    found_y = MR_FALSE;

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Empty directory removal */
    FS_EXPECT_EQ_INT("mkdir empty", mr_fs_mkdir("/empty"), 0);
    FS_EXPECT_EQ_INT("unlink rejects directory", mr_fs_unlink("/empty"),
                     -MR_EISDIR);
    FS_EXPECT_EQ_INT("rmdir empty dir", mr_fs_rmdir("/empty"), 0);
    dir_stat_expect(__test_status, "/empty", -MR_ENOENT);

    /* Non-empty directory removal is rejected */
    FS_EXPECT_EQ_INT("mkdir parent", mr_fs_mkdir("/parent"), 0);
    FS_EXPECT_EQ_INT("mkdir parent/child", mr_fs_mkdir("/parent/child"), 0);
    FS_EXPECT_EQ_INT("rmdir nonempty", mr_fs_rmdir("/parent"), -MR_ENOTEMPTY);
    dir_stat_expect(__test_status, "/parent", 0);
    dir_stat_expect(__test_status, "/parent/child", 0);

    /* Remove children then the parent */
    FS_EXPECT_EQ_INT("rmdir child", mr_fs_rmdir("/parent/child"), 0);
    FS_EXPECT_EQ_INT("rmdir parent", mr_fs_rmdir("/parent"), 0);
    dir_stat_expect(__test_status, "/parent", -MR_ENOENT);

    /* mkdir missing parent / existing leaf */
    FS_EXPECT_EQ_INT("mkdir missing parent", mr_fs_mkdir("/nope/leaf"),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("mkdir again", mr_fs_mkdir("/again"), 0);
    FS_EXPECT_EQ_INT("mkdir exist", mr_fs_mkdir("/again"), -MR_EEXIST);

    /* Rename destination must not already exist */
    ret = mr_fs_open(&file, "/src", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create src", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close src", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/dst", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create dst", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close dst", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("rename over exist", mr_fs_rename("/src", "/dst"),
                     -MR_EEXIST);
    dir_stat_expect(__test_status, "/src", 0);
    dir_stat_expect(__test_status, "/dst", 0);

    /* Same-name rename is a no-op success */
    FS_EXPECT_EQ_INT("rename same name", mr_fs_rename("/src", "/src"), 0);
    dir_stat_expect(__test_status, "/src", 0);

    /* Cross-directory rename within the same FS */
    FS_EXPECT_EQ_INT("mkdir move-a", mr_fs_mkdir("/move-a"), 0);
    FS_EXPECT_EQ_INT("mkdir move-b", mr_fs_mkdir("/move-b"), 0);
    ret = mr_fs_open(&file, "/move-a/item", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create move item", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write move item", mr_fs_write(&file, "m", 1), 1);
        FS_EXPECT_EQ_INT("close move item", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("rename cross dir",
                     mr_fs_rename("/move-a/item", "/move-b/item"), 0);
    dir_stat_expect(__test_status, "/move-a/item", -MR_ENOENT);
    dir_stat_expect(__test_status, "/move-b/item", 0);

    /* Directory rename into its own descendant is rejected */
    FS_EXPECT_EQ_INT("mkdir tree", mr_fs_mkdir("/tree"), 0);
    FS_EXPECT_EQ_INT("mkdir tree/sub", mr_fs_mkdir("/tree/sub"), 0);
    FS_EXPECT_EQ_INT("rename into descendant",
                     mr_fs_rename("/tree", "/tree/sub/loop"), -MR_EINVAL);
    dir_stat_expect(__test_status, "/tree", 0);
    dir_stat_expect(__test_status, "/tree/sub", 0);

    /* Mount-point rename/unlink are busy */
    FS_EXPECT_EQ_INT("mkdir mnt", mr_fs_mkdir("/mnt"), 0);
    FS_EXPECT_EQ_INT("mount nested",
                     mr_fs_mount(MR_NULL, "/mnt", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("rename mountpoint", mr_fs_rename("/mnt", "/mnt2"),
                     -MR_EBUSY);
    FS_EXPECT_EQ_INT("rmdir mountpoint", mr_fs_rmdir("/mnt"), -MR_EBUSY);
    FS_EXPECT_EQ_INT("umount nested", mr_fs_umount("/mnt"), 0);

    /* Root is a mount-point and cannot be unlinked */
    FS_EXPECT_EQ_INT("rmdir root", mr_fs_rmdir("/"), -MR_EBUSY);

    /* readdir enumerates siblings and ends with 0 */
    FS_EXPECT_EQ_INT("mkdir readdir", mr_fs_mkdir("/readdir"), 0);
    ret = mr_fs_open(&file, "/readdir/x", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create readdir x", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close readdir x", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/readdir/y", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create readdir y", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close readdir y", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&dir, "/readdir", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("opendir readdir", ret, 0);
    if (ret == 0) {
        while ((ret = mr_fs_readdir(&dir, &dirent)) > 0) {
            if (mr_strcmp(dirent.name, "x") == 0) {
                found_x = MR_TRUE;
            } else if (mr_strcmp(dirent.name, "y") == 0) {
                found_y = MR_TRUE;
            }
        }
        FS_EXPECT_EQ_INT("readdir eof", ret, 0);
        FS_EXPECT_EQ_INT("found x", found_x, MR_TRUE);
        FS_EXPECT_EQ_INT("found y", found_y, MR_TRUE);
        FS_EXPECT_EQ_INT("closedir readdir", mr_fs_close(&dir), 0);
    }

    /* Directory rename within same parent */
    FS_EXPECT_EQ_INT("rename dir", mr_fs_rename("/again", "/again2"), 0);
    dir_stat_expect(__test_status, "/again", -MR_ENOENT);
    dir_stat_expect(__test_status, "/again2", 0);

    /* Remove the renamed directory */
    FS_EXPECT_EQ_INT("rmdir renamed directory", mr_fs_rmdir("/again2"), 0);
    dir_stat_expect(__test_status, "/again2", -MR_ENOENT);

    /* Open-file still readable after umount of nested FS is covered elsewhere;
     * here ensure umount of root with no open handles succeeds and heap is
     * clean enough for a remount */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    FS_EXPECT_EQ_INT("remount ramfs", fs_test_mount_root("ramfs", 0, MR_NULL),
                     0);
    FS_EXPECT_EQ_INT("final umount", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, open_flags) {
    mr_file_t other;
    mr_file_t file;
    mr_stat_t stat;
    char buffer[8];
    mr_err_t ret;

    /* Check open flags */
    file = (mr_file_t)MR_FILE_INIT(file);
    other = (mr_file_t)MR_FILE_INIT(other);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* O_CREAT creates a regular file */
    ret = mr_fs_open(&file, "/seed", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create seed", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write seed", mr_fs_write(&file, "abcd", 4), 4);
        FS_EXPECT_EQ_INT("close seed", mr_fs_close(&file), 0);
    }

    /* O_CREAT|O_EXCL rejects an existing path */
    FS_EXPECT_EQ_INT(
        "excl existing",
        mr_fs_open(&file, "/seed", MR_O_RDWR | MR_O_CREAT | MR_O_EXCL),
        -MR_EEXIST);

    /* O_CREAT|O_EXCL succeeds for a new path */
    ret = mr_fs_open(&file, "/exclusive", MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
    FS_EXPECT_EQ_INT("excl create", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close exclusive", mr_fs_close(&file), 0);
    }

    /* Missing path without O_CREAT */
    FS_EXPECT_EQ_INT("missing no creat",
                     mr_fs_open(&file, "/missing", MR_O_RDONLY), -MR_ENOENT);

    /* O_CREAT|O_DIRECTORY cannot create a directory */
    FS_EXPECT_EQ_INT(
        "creat directory",
        mr_fs_open(&file, "/newdir", MR_O_RDONLY | MR_O_CREAT | MR_O_DIRECTORY),
        -MR_ENOTDIR);

    /* O_DIRECTORY rejects a regular file */
    FS_EXPECT_EQ_INT("directory on file",
                     mr_fs_open(&file, "/seed", MR_O_RDONLY | MR_O_DIRECTORY),
                     -MR_ENOTDIR);

    /* O_DIRECTORY accepts a directory */
    FS_EXPECT_EQ_INT("mkdir flags-dir", mr_fs_mkdir("/flags-dir"), 0);
    ret = mr_fs_open(&file, "/flags-dir", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("open directory flag", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close directory flag", mr_fs_close(&file), 0);
    }

    /* Directory open for write is rejected */
    FS_EXPECT_EQ_INT("write directory",
                     mr_fs_open(&file, "/flags-dir", MR_O_WRONLY), -MR_EISDIR);
    FS_EXPECT_EQ_INT("rdwr directory",
                     mr_fs_open(&file, "/flags-dir", MR_O_RDWR), -MR_EISDIR);

    /* Access-mode checks on regular files */
    ret = mr_fs_open(&file, "/seed", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open readonly", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write readonly", mr_fs_write(&file, "x", 1),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("read readonly",
                         mr_fs_read(&file, buffer, sizeof(buffer)), 4);
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "abcd", 4), 0);
        FS_EXPECT_EQ_INT("close readonly", mr_fs_close(&file), 0);
    }

    /* Open file */
    ret = mr_fs_open(&file, "/seed", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writeonly", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("read writeonly",
                         mr_fs_read(&file, buffer, sizeof(buffer)), -MR_EBADF);
        FS_EXPECT_EQ_INT("write writeonly", mr_fs_write(&file, "Z", 1), 1);
        FS_EXPECT_EQ_INT("close writeonly", mr_fs_close(&file), 0);
    }

    /* O_TRUNC zeros a writable regular file */
    ret = mr_fs_open(&file, "/seed", MR_O_RDWR | MR_O_TRUNC);
    FS_EXPECT_EQ_INT("open trunc", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("stat trunc open", mr_fs_fstat(&file, &stat), 0);
        FS_EXPECT_EQ_INT("trunc size zero", stat.size, 0);
        FS_EXPECT_EQ_INT("write after trunc", mr_fs_write(&file, "xy", 2), 2);
        FS_EXPECT_EQ_INT("close trunc", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("stat after trunc write", fs_test_stat("/seed", &stat), 0);
    FS_EXPECT_EQ_INT("size after trunc write", stat.size, 2);

    /* O_TRUNC is ignored for a read-only open */
    ret = mr_fs_open(&file, "/seed", MR_O_RDONLY | MR_O_TRUNC);
    FS_EXPECT_EQ_INT("open trunc readonly", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("stat trunc readonly", mr_fs_fstat(&file, &stat), 0);
        FS_EXPECT_EQ_INT("trunc readonly keeps size", stat.size, 2);
        FS_EXPECT_EQ_INT("close trunc readonly", mr_fs_close(&file), 0);
    }

    /* Invalid access mode: both WRONLY and RDWR bits set (ACCMODE == 3) */
    FS_EXPECT_EQ_INT("invalid accmode",
                     mr_fs_open(&file, "/seed", MR_O_WRONLY | MR_O_RDWR),
                     -MR_EINVAL);

    /* Zero-length read and write */
    ret = mr_fs_open(&file, "/seed", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open zero io", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("read zero", mr_fs_read(&file, buffer, 0), 0);
        FS_EXPECT_EQ_INT("write zero", mr_fs_write(&file, buffer, 0), 0);
        FS_EXPECT_EQ_INT("close zero io", mr_fs_close(&file), 0);
    }

    /* Directory cannot be read as a file */
    ret = mr_fs_open(&file, "/flags-dir", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open dir for read", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("read directory",
                         mr_fs_read(&file, buffer, sizeof(buffer)), -MR_EISDIR);
        FS_EXPECT_EQ_INT("close dir for read", mr_fs_close(&file), 0);
    }

    /* Readdir rejects a regular file handle opened without O_DIRECTORY */
    ret = mr_fs_open(&other, "/seed", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open file readdir", ret, 0);
    if (ret == 0) {
        mr_dirent_t dirent;

        FS_EXPECT_EQ_INT("readdir on file", mr_fs_readdir(&other, &dirent),
                         -MR_ENOTDIR);
        FS_EXPECT_EQ_INT("close file readdir", mr_fs_close(&other), 0);
    }

    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, truncate) {
    mr_ssize_t io_ret;
    char buffer[16];
    mr_file_t file;
    mr_stat_t stat;
    mr_file_t ro;
    mr_err_t ret;

    /* Check file truncation */
    file = (mr_file_t)MR_FILE_INIT(file);
    ro = (mr_file_t)MR_FILE_INIT(ro);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Seed a regular file */
    ret = mr_fs_open(&file, "/trunc", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create trunc file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write seed", mr_fs_write(&file, "0123456789", 10), 10);

    /* Same-size truncate is a no-op */
    FS_EXPECT_EQ_INT("truncate same size", mr_fs_ftruncate(&file, 10), 0);
    FS_EXPECT_EQ_INT("stat same size", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("same size value", stat.size, 10);

    /* Shrink */
    FS_EXPECT_EQ_INT("truncate shrink", mr_fs_ftruncate(&file, 4), 0);
    FS_EXPECT_EQ_INT("stat shrink", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("shrink size", stat.size, 4);
    FS_EXPECT_EQ_INT("seek shrink head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read shrink", io_ret, 4);
    if (io_ret == 4) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "0123", 4), 0);
    }

    /* Grow with zero fill */
    FS_EXPECT_EQ_INT("truncate grow", mr_fs_ftruncate(&file, 8), 0);
    FS_EXPECT_EQ_INT("stat grow", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("grow size", stat.size, 8);
    FS_EXPECT_EQ_INT("seek grow head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read grow", io_ret, 8);
    if (io_ret == 8) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "0123\0\0\0\0", 8), 0);
    }

    /* Truncate to zero */
    FS_EXPECT_EQ_INT("truncate zero", mr_fs_ftruncate(&file, 0), 0);
    FS_EXPECT_EQ_INT("stat zero", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("zero size", stat.size, 0);
    FS_EXPECT_EQ_INT("seek zero head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("read empty", mr_fs_read(&file, buffer, sizeof(buffer)),
                     0);

    /* Hole write beyond EOF zero-fills the gap */
    FS_EXPECT_EQ_INT("seek hole", mr_fs_lseek(&file, 4, MR_SEEK_SET), 4);
    FS_EXPECT_EQ_INT("write hole", mr_fs_write(&file, "AB", 2), 2);
    FS_EXPECT_EQ_INT("stat hole", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("hole size", stat.size, 6);
    FS_EXPECT_EQ_INT("seek hole head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read hole", io_ret, 6);
    if (io_ret == 6) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "\0\0\0\0AB", 6), 0);
    }

    /* Negative length is invalid */
    FS_EXPECT_EQ_INT("truncate negative", mr_fs_ftruncate(&file, -1),
                     -MR_EINVAL);

    /* Truncate does not change the file position */
    FS_EXPECT_EQ_INT("seek mid", mr_fs_lseek(&file, 2, MR_SEEK_SET), 2);
    FS_EXPECT_EQ_INT("truncate keep pos size", mr_fs_ftruncate(&file, 3), 0);
    FS_EXPECT_EQ_INT("position after truncate",
                     mr_fs_lseek(&file, 0, MR_SEEK_CUR), 2);

    /* Close file */
    FS_EXPECT_EQ_INT("close trunc file", mr_fs_close(&file), 0);

    /* Read-only handle cannot truncate */
    ret = mr_fs_open(&ro, "/trunc", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open readonly trunc", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("truncate readonly", mr_fs_ftruncate(&ro, 1),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("close readonly trunc", mr_fs_close(&ro), 0);
    }

    /* Directory truncate is rejected */
    FS_EXPECT_EQ_INT("mkdir trunc-dir", mr_fs_mkdir("/trunc-dir"), 0);
    ret = mr_fs_open(&file, "/trunc-dir", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open trunc-dir", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("truncate directory", mr_fs_ftruncate(&file, 0),
                         -MR_EISDIR);
        FS_EXPECT_EQ_INT("close trunc-dir", mr_fs_close(&file), 0);
    }

    /* Closed handle */
    FS_EXPECT_EQ_INT("truncate closed", mr_fs_ftruncate(&file, 0), -MR_EBADF);

    /* Seek edges on an empty file */
    ret = mr_fs_open(&file, "/seek-edge", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create seek-edge", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("seek end empty", mr_fs_lseek(&file, 0, MR_SEEK_END),
                         0);
        FS_EXPECT_EQ_INT("seek cur empty", mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                         0);
        FS_EXPECT_EQ_INT("seek invalid whence", mr_fs_lseek(&file, 0, 99),
                         -MR_EINVAL);
        FS_EXPECT_EQ_INT("seek negative rejected",
                         mr_fs_lseek(&file, -5, MR_SEEK_SET), -MR_EINVAL);
        FS_EXPECT_EQ_INT("close seek-edge", mr_fs_close(&file), 0);
    }
_exit:
    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, relative) {
    char cwd_exact[6];
    mr_file_t file;
    char cwd[32];
    char cwd_short[5] = {'X', 'X', 'X', 'X', '\0'};
    char root_exact[2];
    char root_short[1] = {'X'};
    mr_stat_t stat;
    mr_err_t ret;

    /* Check relative paths */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Select a working directory */
    FS_EXPECT_EQ_INT("mkdir base", mr_fs_mkdir("/base"), 0);
    FS_EXPECT_EQ_INT("chdir base", mr_fs_chdir("/base"), 0);
    FS_EXPECT_EQ_INT("getcwd base", mr_fs_getcwd(cwd, sizeof(cwd)), 5);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(cwd, "/base"), 0);
    FS_EXPECT_EQ_INT("getcwd exact size",
                     mr_fs_getcwd(cwd_exact, sizeof(cwd_exact)), 5);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(cwd_exact, "/base"), 0);
    FS_EXPECT_EQ_INT("getcwd short size",
                     mr_fs_getcwd(cwd_short, sizeof(cwd_short)), -MR_ERANGE);
    FS_EXPECT_EQ_INT("getcwd short keeps data", cwd_short[0], 'X');

    /* Relative file operations use CWD */
    ret = mr_fs_open(&file, "file", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create relative file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write relative file", mr_fs_write(&file, "data", 4),
                         4);
        FS_EXPECT_EQ_INT("close relative file", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("stat relative file", fs_test_stat("/base/file", &stat),
                     0);
    FS_EXPECT_EQ_INT("rename relative file", mr_fs_rename("file", "renamed"),
                     0);
    FS_EXPECT_EQ_INT("old relative name absent",
                     fs_test_stat("/base/file", &stat), -MR_ENOENT);

    /* Dot, dot-dot and repeated separators are normalized during lookup */
    FS_EXPECT_EQ_INT("mkdir relative directory", mr_fs_mkdir("dir"), 0);
    ret = mr_fs_open(&file, "dir/../renamed", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open through dot-dot", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close dot-dot file", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mkdir missing repeated parent",
                     mr_fs_mkdir("repeat//nested"), -MR_ENOENT);
    FS_EXPECT_EQ_INT("mkdir repeated base", mr_fs_mkdir("repeat"), 0);
    FS_EXPECT_EQ_INT("mkdir repeated nested", mr_fs_mkdir("repeat//nested"), 0);

    /* CWD can move with relative paths */
    FS_EXPECT_EQ_INT("chdir relative directory", mr_fs_chdir("dir"), 0);
    FS_EXPECT_EQ_INT("getcwd relative directory",
                     mr_fs_getcwd(cwd, sizeof(cwd)), 9);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(cwd, "/base/dir"), 0);
    FS_EXPECT_EQ_INT("chdir parent", mr_fs_chdir(".."), 0);

    /* Remove relative namespace entries */
    FS_EXPECT_EQ_INT("unlink relative file", mr_fs_unlink("renamed"), 0);
    FS_EXPECT_EQ_INT("rmdir relative directory", mr_fs_rmdir("dir"), 0);
    FS_EXPECT_EQ_INT("rmdir repeated nested", mr_fs_rmdir("repeat/nested"), 0);
    FS_EXPECT_EQ_INT("rmdir repeated base", mr_fs_rmdir("repeat"), 0);
    FS_EXPECT_EQ_INT("chdir root", mr_fs_chdir("/"), 0);
    FS_EXPECT_EQ_INT("getcwd root exact size",
                     mr_fs_getcwd(root_exact, sizeof(root_exact)), 1);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(root_exact, "/"), 0);
    FS_EXPECT_EQ_INT("getcwd root short size",
                     mr_fs_getcwd(root_short, sizeof(root_short)), -MR_ERANGE);
    FS_EXPECT_EQ_INT("getcwd root short keeps data", root_short[0], 'X');
    FS_EXPECT_EQ_INT("rmdir base", mr_fs_rmdir("/base"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
static void rename_cwd_expect_path(volatile mr_uint32_t *__test_status,
                                   const char *name, const char *expected) {
    mr_ssize_t ret;
    char cwd[32];

    ret = mr_fs_getcwd(cwd, sizeof(cwd));
    FS_EXPECT_EQ_INT(name, ret, (mr_ssize_t)mr_strlen(expected));
    if (ret >= 0) {
        MR_TEST_EXPECT_EQ_INT(mr_strcmp(cwd, expected), 0);
    }
}

MR_TEST(fs, rename_cwd) {
    mr_ssize_t io_ret;
    mr_bool_t mounted;
    mr_file_t file;
    mr_stat_t stat;
    char buffer[8];
    mr_err_t ret;

    /* Check rename cwd */
    file = (mr_file_t)MR_FILE_INIT(file);
    mounted = MR_FALSE;

    /* Mount RamFS and prepare two namespace branches */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }
    mounted = MR_TRUE;
    ret = mr_fs_mkdir("/tree");
    FS_EXPECT_EQ_INT("mkdir tree", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_mkdir("/tree/child");
    FS_EXPECT_EQ_INT("mkdir child", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_mkdir("/outside");
    FS_EXPECT_EQ_INT("mkdir outside", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Keep an open file inside the active directory */
    ret = mr_fs_chdir("/tree/child");
    FS_EXPECT_EQ_INT("chdir child", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    rename_cwd_expect_path(__test_status, "cwd before rename", "/tree/child");
    ret = mr_fs_open(&file, "active", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create active", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write active", mr_fs_write(&file, "seed", 4), 4);

    /* Moving an ancestor updates the visible CWD without losing its identity */
    FS_EXPECT_EQ_INT("rename active ancestor",
                     mr_fs_rename("/tree", "/renamed"), 0);
    rename_cwd_expect_path(__test_status, "cwd after ancestor rename",
                           "/renamed/child");

    /* Move the open file out of CWD and retain access through its handle */
    FS_EXPECT_EQ_INT("move open file", mr_fs_rename("active", "/outside/moved"),
                     0);
    FS_EXPECT_EQ_INT("old active name absent", fs_test_stat("active", &stat),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("moved file present",
                     fs_test_stat("/outside/moved", &stat), 0);
    rename_cwd_expect_path(__test_status, "cwd after file move",
                           "/renamed/child");
    FS_EXPECT_EQ_INT("seek moved open file", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                     0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read moved open file", io_ret, 4);
    if (io_ret == 4) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "seed", 4), 0);
    }
    FS_EXPECT_EQ_INT("close moved open file", mr_fs_close(&file), 0);

    /* Remove the moved namespace while preserving normal cleanup order */
    FS_EXPECT_EQ_INT("chdir root", mr_fs_chdir("/"), 0);
    FS_EXPECT_EQ_INT("rmdir moved child", mr_fs_rmdir("/renamed/child"), 0);
    FS_EXPECT_EQ_INT("rmdir renamed tree", mr_fs_rmdir("/renamed"), 0);
    FS_EXPECT_EQ_INT("unlink moved file", mr_fs_unlink("/outside/moved"), 0);
    FS_EXPECT_EQ_INT("rmdir outside", mr_fs_rmdir("/outside"), 0);
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close active on cleanup", mr_fs_close(&file), 0);
    }
    if (mounted) {
        FS_EXPECT_EQ_INT("cleanup chdir root", mr_fs_chdir("/"), 0);
        FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    }
}
static void path_stat_type(volatile mr_uint32_t *__test_status,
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

MR_TEST(fs, path_resolve) {
    char long_path[MR_CFG_FS_PATH_LEN + 8];
    mr_file_t file;
    mr_stat_t stat;
    mr_err_t ret;

    /* Check path resolve */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Build a nested tree for . / .. resolution */
    FS_EXPECT_EQ_INT("mkdir a", mr_fs_mkdir("/a"), 0);
    FS_EXPECT_EQ_INT("mkdir a/b", mr_fs_mkdir("/a/b"), 0);
    FS_EXPECT_EQ_INT("mkdir a/b/c", mr_fs_mkdir("/a/b/c"), 0);
    ret = mr_fs_open(&file, "/a/b/c/leaf", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create leaf", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write leaf", mr_fs_write(&file, "L", 1), 1);
        FS_EXPECT_EQ_INT("close leaf", mr_fs_close(&file), 0);
    }

    /* Multi-level . and .. */
    path_stat_type(__test_status, "/a/./b/../b/./c/leaf", 0, MR_INODE_REG);
    path_stat_type(__test_status, "/a/b/c/../../b/c/leaf", 0, MR_INODE_REG);
    path_stat_type(__test_status, "/a/b/c/../../../a/b/c", 0, MR_INODE_DIR);

    /* Root .. stays at root */
    FS_EXPECT_EQ_INT("chdir root", mr_fs_chdir("/"), 0);
    path_stat_type(__test_status, "/..", 0, MR_INODE_DIR);
    path_stat_type(__test_status, "/../a", 0, MR_INODE_DIR);
    path_stat_type(__test_status, "/../../a/b", 0, MR_INODE_DIR);

    /* Relative .. from a nested cwd */
    FS_EXPECT_EQ_INT("chdir a/b/c", mr_fs_chdir("/a/b/c"), 0);
    path_stat_type(__test_status, ".", 0, MR_INODE_DIR);
    path_stat_type(__test_status, "..", 0, MR_INODE_DIR);
    path_stat_type(__test_status, "../c/leaf", 0, MR_INODE_REG);
    path_stat_type(__test_status, "../../b/c/leaf", 0, MR_INODE_REG);
    path_stat_type(__test_status, "../../../a", 0, MR_INODE_DIR);

    /* Empty components via repeated slashes still resolve */
    path_stat_type(__test_status, "////a////b//c//leaf", 0, MR_INODE_REG);

    /* A regular file cannot be used as an intermediate component */
    ret = mr_fs_open(&file, "/a/file", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create intermediate file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close intermediate file", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("open through file",
                     mr_fs_open(&file, "/a/file/x", MR_O_RDONLY), -MR_ENOTDIR);
    FS_EXPECT_EQ_INT("stat through file", fs_test_stat("/a/file/x", &stat),
                     -MR_ENOTDIR);
    FS_EXPECT_EQ_INT("mkdir through file", mr_fs_mkdir("/a/file/x"),
                     -MR_ENOTDIR);

    /* Path length limit: fs_lookup rejects len >= MR_CFG_FS_PATH_LEN */
    mr_memset(long_path, 'p', sizeof(long_path) - 1U);
    long_path[sizeof(long_path) - 1U] = '\0';
    long_path[0] = '/';
    FS_EXPECT_EQ_INT("path too long", mr_fs_open(&file, long_path, MR_O_RDONLY),
                     -MR_ENAMETOOLONG);
    FS_EXPECT_EQ_INT("stat path too long", fs_test_stat(long_path, &stat),
                     -MR_ENAMETOOLONG);

    /* Open file */
    long_path[MR_CFG_FS_PATH_LEN] = '\0';
    FS_EXPECT_EQ_INT("path max len", mr_fs_open(&file, long_path, MR_O_RDONLY),
                     -MR_ENAMETOOLONG);

    /* Long dentry names use the heap path (beyond inline name length) */
    FS_EXPECT_EQ_INT("mkdir long name", mr_fs_mkdir("/longnamedir"), 0);
    ret = mr_fs_open(&file, "/longnamedir/longfilename",
                     MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create long filename", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write long filename", mr_fs_write(&file, "ok", 2), 2);
        FS_EXPECT_EQ_INT("close long filename", mr_fs_close(&file), 0);
    }
    path_stat_type(__test_status, "/longnamedir/longfilename", 0, MR_INODE_REG);

    /* Short names fit the inline buffer */
    ret = mr_fs_open(&file, "/ab", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create short name", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close short name", mr_fs_close(&file), 0);
    }
    path_stat_type(__test_status, "/ab", 0, MR_INODE_REG);

    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, lifecycle_edges) {
    mr_file_t replacement;
    mr_ssize_t io_ret;
    mr_file_t held;
    mr_stat_t stat;
    char buffer[8];
    mr_err_t ret;

    /* Check lifecycle edges */
    held = (mr_file_t)MR_FILE_INIT(held);
    replacement = (mr_file_t)MR_FILE_INIT(replacement);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* An unlinked open file remains usable until its last handle is closed */
    ret = mr_fs_open(&held, "/held", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create held file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write held file", mr_fs_write(&held, "old", 3), 3);
        FS_EXPECT_EQ_INT("unlink held file", mr_fs_unlink("/held"), 0);
        FS_EXPECT_EQ_INT("held path absent", fs_test_stat("/held", &stat),
                         -MR_ENOENT);
    }

    /* Recreating the pathname must produce a separate inode and data stream */
    ret = mr_fs_open(&replacement, "/held", MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
    FS_EXPECT_EQ_INT("recreate held path", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write replacement",
                         mr_fs_write(&replacement, "new", 3), 3);
    }

    /* Seek file */
    if (held.inode) {
        FS_EXPECT_EQ_INT("seek unlinked held",
                         mr_fs_lseek(&held, 0, MR_SEEK_SET), 0);
        io_ret = mr_fs_read(&held, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read unlinked held", io_ret, 3);
        if (io_ret == 3) {
            MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "old", 3), 0);
        }
        FS_EXPECT_EQ_INT("close unlinked held", mr_fs_close(&held), 0);
    }
    if (replacement.inode) {
        FS_EXPECT_EQ_INT("seek replacement",
                         mr_fs_lseek(&replacement, 0, MR_SEEK_SET), 0);
        io_ret = mr_fs_read(&replacement, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read replacement", io_ret, 3);
        if (io_ret == 3) {
            MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "new", 3), 0);
        }
        FS_EXPECT_EQ_INT("close replacement", mr_fs_close(&replacement), 0);
    }

    /* Unlink file */
    FS_EXPECT_EQ_INT("unlink replacement", mr_fs_unlink("/held"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
MR_TEST(fs, io_errors) {
    mr_file_t file;
    char buffer[8];
    mr_file_t dir;
    mr_err_t ret;

    /* Check I/O errors */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Seed nodes */
    ret = mr_fs_open(&file, "/io", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create io", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write io seed", mr_fs_write(&file, "abc", 3), 3);
        FS_EXPECT_EQ_INT("close io", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mkdir iodir", mr_fs_mkdir("/iodir"), 0);

    /* Read on write-only handle */
    ret = mr_fs_open(&file, "/io", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writeonly io", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("read writeonly", mr_fs_read(&file, buffer, 1),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("close writeonly io", mr_fs_close(&file), 0);
    }

    /* Write on read-only handle */
    ret = mr_fs_open(&file, "/io", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open readonly io", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write readonly", mr_fs_write(&file, "x", 1),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("close readonly io", mr_fs_close(&file), 0);
    }

    /* Write / read on a directory handle. A directory is always opened
     * read-only, so write hits the read-only check(-MR_EBADF) before the
     * directory check, while read hits the directory check */
    ret = mr_fs_open(&dir, "/iodir", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open iodir", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write directory", mr_fs_write(&dir, "x", 1),
                         -MR_EBADF);
        FS_EXPECT_EQ_INT("read directory", mr_fs_read(&dir, buffer, 1),
                         -MR_EISDIR);
        FS_EXPECT_EQ_INT("close iodir", mr_fs_close(&dir), 0);
    }

    /* Operations on a closed handle */
    FS_EXPECT_EQ_INT("seek closed", mr_fs_lseek(&file, 1, MR_SEEK_SET),
                     -MR_EBADF);
    FS_EXPECT_EQ_INT("position closed", mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                     -MR_EBADF);
    FS_EXPECT_EQ_INT("truncate closed", mr_fs_ftruncate(&file, 1), -MR_EBADF);

    /* getcwd buffer too small at root */
    FS_EXPECT_EQ_INT("chdir root", mr_fs_chdir("/"), 0);
    FS_EXPECT_EQ_INT("getcwd size1", mr_fs_getcwd(buffer, 1), -MR_ERANGE);
    FS_EXPECT_EQ_INT("getcwd root", mr_fs_getcwd(buffer, 2), 1);
    MR_TEST_EXPECT_EQ_INT(buffer[0], '/');

    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}
/* Backend sync and ioctl dispatch. */
/* Mock FS with sync/ioctl hooks */
static mr_size_t __sync_calls;
static mr_size_t __ioctl_calls;
static int __last_ioctl_cmd;
static void *__last_ioctl_arg;
static mr_err_t __sync_ret;

static mr_err_t syncfs_inode_create(mr_inode_t *dir, const char *name,
                                    mr_inode_type_t type, mr_inode_t **out);
static mr_err_t syncfs_file_sync(mr_file_t *file);
static mr_err_t syncfs_file_ioctl(mr_file_t *file, int cmd, void *arg);
static mr_err_t syncfs_mount(mr_sblock_t *sb, const char *source, int flags,
                             void *data);

static const mr_inode_ops_t __syncfs_inode_ops = {
    .create = syncfs_inode_create,
};

static const mr_file_ops_t __syncfs_file_ops = {
    .fsync = syncfs_file_sync,
    .ioctl = syncfs_file_ioctl,
};

static mr_file_system_t __syncfs
    = MR_FILE_SYSTEM_INIT("syncfs", syncfs_mount, MR_NULL);

static mr_err_t syncfs_inode_create(mr_inode_t *dir, const char *name,
                                    mr_inode_type_t type, mr_inode_t **out) {
    MR_IGNORE(dir);
    MR_IGNORE(name);

    *out = mr_inode_create(type, &__syncfs_inode_ops, &__syncfs_file_ops,
                           MR_NULL);
    return (*out) ? 0 : -MR_ENOMEM;
}

static mr_err_t syncfs_file_sync(mr_file_t *file) {
    MR_IGNORE(file);

    __sync_calls++;
    return __sync_ret;
}

static mr_err_t syncfs_file_ioctl(mr_file_t *file, int cmd, void *arg) {
    MR_IGNORE(file);

    __ioctl_calls++;
    __last_ioctl_cmd = cmd;
    __last_ioctl_arg = arg;
    return (cmd == 0x55) ? 0 : -MR_EINVAL;
}

static mr_err_t syncfs_mount(mr_sblock_t *sb, const char *source, int flags,
                             void *data) {
    MR_IGNORE(source);
    MR_IGNORE(flags);
    MR_IGNORE(data);

    sb->root = mr_inode_create(MR_INODE_DIR, &__syncfs_inode_ops,
                               &__syncfs_file_ops, MR_NULL);
    return sb->root ? 0 : -MR_ENOMEM;
}

MR_TEST(fs, sync_ioctl) {
    mr_file_t file;
    mr_err_t ret;
    int arg;

    /* Check sync ioctl */
    file = (mr_file_t)MR_FILE_INIT(file);
    arg = 7;

    /* RamFS has no sync/ioctl hooks */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Open file */
    ret = mr_fs_open(&file, "/nosync", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create nosync", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("ramfs sync", mr_fs_fsync(&file), -MR_ENOSYS);
        FS_EXPECT_EQ_INT("ramfs ioctl", mr_fs_ioctl(&file, 1, MR_NULL),
                         -MR_ENOSYS);
        FS_EXPECT_EQ_INT("close nosync", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);

    /* Closed-handle rejection */
    FS_EXPECT_EQ_INT("sync closed", mr_fs_fsync(&file), -MR_EBADF);
    FS_EXPECT_EQ_INT("ioctl closed", mr_fs_ioctl(&file, 1, MR_NULL), -MR_EBADF);

    /* Register and exercise a FS that implements both hooks */
    ret = mr_file_system_register(&__syncfs);
    if ((ret != 0) && (ret != -MR_EEXIST)) {
        FS_EXPECT_EQ_INT("register syncfs", ret, 0);
        return;
    }

    /* Prepare test data */
    __sync_calls = 0;
    __ioctl_calls = 0;
    __last_ioctl_cmd = 0;
    __last_ioctl_arg = MR_NULL;
    __sync_ret = 0;

    /* Mount root file system */
    ret = fs_test_mount_root("syncfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount syncfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Open file */
    ret = mr_fs_open(&file, "/hooked", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create hooked", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("sync hooked", mr_fs_fsync(&file), 0);
        FS_EXPECT_EQ_INT("sync call count", (mr_int64_t)__sync_calls, 1);
        __sync_ret = -MR_EIO;
        FS_EXPECT_EQ_INT("sync error", mr_fs_fsync(&file), -MR_EIO);
        FS_EXPECT_EQ_INT("sync error call count", (mr_int64_t)__sync_calls, 2);
        __sync_ret = 0;
        FS_EXPECT_EQ_INT("ioctl good", mr_fs_ioctl(&file, 0x55, &arg), 0);
        FS_EXPECT_EQ_INT("ioctl call count", (mr_int64_t)__ioctl_calls, 1);
        FS_EXPECT_EQ_INT("ioctl cmd", __last_ioctl_cmd, 0x55);
        MR_TEST_EXPECT_EQ_PTR(__last_ioctl_arg, &arg);
        FS_EXPECT_EQ_INT("ioctl bad cmd", mr_fs_ioctl(&file, 0, MR_NULL),
                         -MR_EINVAL);
        FS_EXPECT_EQ_INT("close hooked", mr_fs_close(&file), 0);
    }

    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount syncfs", mr_fs_umount("/"), 0);
    return;
}

/* Overlong leaf length used to probe the missing leaf-length validation */
#define CORE_LONG_LEAF_LEN (300)
/* Create/unlink cycles for the heap balance check */
#define CORE_CHURN_CYCLES (6)

MR_TEST(fs, core_trailing_slash) {
    mr_file_t file;
    mr_err_t ret;

    /* Check trailing slash handling */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Build a directory and a regular file */
    FS_EXPECT_EQ_INT("mkdir d", mr_fs_mkdir("/d"), 0);
    ret = mr_fs_open(&file, "/d/f", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create f", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write f", mr_fs_write(&file, "F", 1), 1);
        FS_EXPECT_EQ_INT("close f", mr_fs_close(&file), 0);
    }

    /* A trailing slash is normalized for directories but requires files to
     * be directories */
    path_stat_type(__test_status, "/d/", 0, MR_INODE_DIR);
    path_stat_type(__test_status, "/d/f/", -MR_ENOTDIR, MR_INODE_REG);
    path_stat_type(__test_status, "/d//f//", -MR_ENOTDIR, MR_INODE_REG);
    ret = mr_fs_open(&file, "/d/", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("open dir trailing slash", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close dir trailing slash", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/d/f/", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open file trailing slash", ret, -MR_ENOTDIR);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close file trailing slash", mr_fs_close(&file), 0);
    }

    /* Creation rejects a trailing slash or a bare root leaf */
    FS_EXPECT_EQ_INT("mkdir trailing slash", mr_fs_mkdir("/d2/"), -MR_EINVAL);
    FS_EXPECT_EQ_INT("mkdir root", mr_fs_mkdir("/"), -MR_EINVAL);
    FS_EXPECT_EQ_INT("mkdir double slash", mr_fs_mkdir("//"), -MR_EINVAL);
    FS_EXPECT_EQ_INT("create trailing slash",
                     mr_fs_open(&file, "/missing/", MR_O_RDWR | MR_O_CREAT),
                     -MR_EINVAL);

    /* Clean up */
    FS_EXPECT_EQ_INT("unlink f", mr_fs_unlink("/d/f"), 0);
    FS_EXPECT_EQ_INT("rmdir d", mr_fs_rmdir("/d"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_name_length_bounds) {
    static const mr_size_t core_name_lens[3] = {31, 32, 33};
    char path[MR_CFG_FS_PATH_LEN + 16];
    mr_file_t file;
    mr_err_t ret;
    mr_size_t i;

    /* Check name length limits */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Names around the inline boundary (32) use both storage paths */
    for (i = 0; i < 3U; i++) {
        path[0] = '/';
        mr_memset(&path[1], 'n', core_name_lens[i]);
        path[1 + core_name_lens[i]] = '\0';
        ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT);
        FS_EXPECT_EQ_INT("create boundary name", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("close boundary name", mr_fs_close(&file), 0);
        }
        path_stat_type(__test_status, path, 0, MR_INODE_REG);
        FS_EXPECT_EQ_INT("unlink boundary name", mr_fs_unlink(path), 0);
    }

    /* A 255-character component keeps the path below the limit */
    mr_memset(path, 'p', 255U);
    path[255U] = '\0';
    path[0] = '/';
    ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create 255 name", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close 255 name", mr_fs_close(&file), 0);
    }
    path_stat_type(__test_status, path, 0, MR_INODE_REG);
    FS_EXPECT_EQ_INT("unlink 255 name", mr_fs_unlink(path), 0);

    /* A 258-character component leaves a 259-character path */
    mr_memset(path, 'q', 258U);
    path[258U] = '\0';
    path[0] = '/';
    ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create 258 name", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close 258 name", mr_fs_close(&file), 0);
    }
    path_stat_type(__test_status, path, 0, MR_INODE_REG);
    FS_EXPECT_EQ_INT("unlink 258 name", mr_fs_unlink(path), 0);

    /* A 259-character component reaches exactly the path limit */
    mr_memset(path, 'r', 259U);
    path[259U] = '\0';
    path[0] = '/';
    ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create 259 name", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close 259 name", mr_fs_close(&file), 0);
    }
    path_stat_type(__test_status, path, 0, MR_INODE_REG);
    FS_EXPECT_EQ_INT("unlink 259 name", mr_fs_unlink(path), 0);

    /* A 260-character component makes the path exceed the limit */
    mr_memset(path, 's', 260U);
    path[260U] = '\0';
    path[0] = '/';
    FS_EXPECT_EQ_INT("create 260 name",
                     mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT),
                     -MR_ENAMETOOLONG);
    path_stat_type(__test_status, path, -MR_ENAMETOOLONG, MR_INODE_REG);

    /* Unmount file system */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_leaf_length_unchecked) {
    char path[MR_CFG_FS_PATH_LEN + 64];
    mr_file_t file;
    mr_err_t ret;

    /* Check long leaf names */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }
    FS_EXPECT_EQ_INT("mkdir keep", mr_fs_mkdir("/keep"), 0);

    /* Build "/keep/<300 characters>" */
    mr_memset(path, 'n', CORE_LONG_LEAF_LEN);
    path[CORE_LONG_LEAF_LEN] = '\0';
    mr_memcpy(path, "/keep/", 6U);

    /* Creation entry points must enforce the full path limit */
    FS_EXPECT_EQ_INT("mkdir overlong leaf", mr_fs_mkdir(path),
                     -MR_ENAMETOOLONG);
    path_stat_type(__test_status, path, -MR_ENAMETOOLONG, MR_INODE_DIR);

    /* O_CREAT is guarded by the full-path length check in fs_lookup */
    ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create overlong leaf", ret, -MR_ENAMETOOLONG);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close overlong leaf", mr_fs_close(&file), 0);
    }

    /* rename validates only the destination parent, not the leaf */
    ret = mr_fs_open(&file, "/keep/movable", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create movable", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close movable", mr_fs_close(&file), 0);
    }

    /* Rename must enforce the same full path limit */
    FS_EXPECT_EQ_INT("rename overlong leaf",
                     mr_fs_rename("/keep/movable", path), -MR_ENAMETOOLONG);

    /* Tolerant cleanup: the bug leaves unremovable nodes behind */
    ret = mr_fs_unlink("/keep/movable");
    if (ret != 0) {
        FS_EXPECT_EQ_INT("movable moved away", ret, -MR_ENOENT);
    }
    ret = mr_fs_rmdir(path);
    if (ret != 0) {
        FS_EXPECT_EQ_INT("overlong dir unremovable", ret, -MR_ENAMETOOLONG);
    }
    FS_EXPECT_EQ_INT("rmdir keep", mr_fs_rmdir("/keep"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_dir_lseek) {
    static const char *const core_dir_names[3] = {"da", "db", "dc"};
    mr_file_t file;
    mr_file_t dir;
    mr_dirent_t dirent;
    mr_size_t i;
    char path[16];
    mr_err_t ret;

    /* Init test state */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Three children in creation order */
    FS_EXPECT_EQ_INT("mkdir dh", mr_fs_mkdir("/dh"), 0);
    for (i = 0; i < 3U; i++) {
        mr_snprintf(path, sizeof(path), "/dh/%s", core_dir_names[i]);
        ret = mr_fs_open(&file, path, MR_O_WRONLY | MR_O_CREAT);
        FS_EXPECT_EQ_INT("create dir child", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("close dir child", mr_fs_close(&file), 0);
        }
    }

    /* Sequential readdir walks the children in creation order */
    ret = mr_fs_open(&dir, "/dh", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("opendir dh", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_readdir(&dir, &dirent);
    FS_EXPECT_EQ_INT("readdir first", ret, 1);
    if (ret == 1) {
        FS_EXPECT_EQ_INT("first name", mr_strcmp(dirent.name, "da"), 0);
        FS_EXPECT_EQ_INT("first type", dirent.type, MR_INODE_REG);
    }

    /* Seek back to zero replays the first entry */
    FS_EXPECT_EQ_INT("seek dir zero", mr_fs_lseek(&dir, 0, MR_SEEK_SET), 0);
    ret = mr_fs_readdir(&dir, &dirent);
    FS_EXPECT_EQ_INT("replay first", ret, 1);
    if (ret == 1) {
        FS_EXPECT_EQ_INT("replay name", mr_strcmp(dirent.name, "da"), 0);
    }

    /* Seek forward skips entries */
    FS_EXPECT_EQ_INT("seek dir skip", mr_fs_lseek(&dir, 2, MR_SEEK_SET), 2);
    ret = mr_fs_readdir(&dir, &dirent);
    FS_EXPECT_EQ_INT("readdir skipped", ret, 1);
    if (ret == 1) {
        FS_EXPECT_EQ_INT("skipped name", mr_strcmp(dirent.name, "dc"), 0);
    }

    /* A position beyond the child count reports end-of-directory */
    FS_EXPECT_EQ_INT("seek dir past end", mr_fs_lseek(&dir, 100, MR_SEEK_SET),
                     100);
    FS_EXPECT_EQ_INT("readdir past end", mr_fs_readdir(&dir, &dirent), 0);

    /* Seek back within range is valid and still reports no entries there */
    FS_EXPECT_EQ_INT("seek dir back", mr_fs_lseek(&dir, -1, MR_SEEK_CUR), 99);
    FS_EXPECT_EQ_INT("readdir after back seek", mr_fs_readdir(&dir, &dirent),
                     0);

    /* A negative resulting position is rejected and keeps the position */
    FS_EXPECT_EQ_INT("seek dir negative set",
                     mr_fs_lseek(&dir, -5, MR_SEEK_SET), -MR_EINVAL);
    FS_EXPECT_EQ_INT("readdir after rejected seek",
                     mr_fs_readdir(&dir, &dirent), 0);
    FS_EXPECT_EQ_INT("seek dir negative set",
                     mr_fs_lseek(&dir, -5, MR_SEEK_SET), -MR_EINVAL);

    /* Close file */
    FS_EXPECT_EQ_INT("closedir dh", mr_fs_close(&dir), 0);
_exit:
    /* Check directory seek */
    for (i = 0; i < 3U; i++) {
        mr_snprintf(path, sizeof(path), "/dh/%s", core_dir_names[i]);
        FS_EXPECT_EQ_INT("unlink dir child", mr_fs_unlink(path), 0);
    }
    FS_EXPECT_EQ_INT("rmdir dh", mr_fs_rmdir("/dh"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_dir_reuse_and_cwd) {
    mr_dirent_t dirent;
    mr_ssize_t cwd_ret;
    mr_file_t file;
    mr_file_t dir;
    mr_err_t ret;
    char cwd[8];

    /* Check directory reuse and cwd */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Open a directory handle and drain it */
    FS_EXPECT_EQ_INT("mkdir dh2", mr_fs_mkdir("/dh2"), 0);
    ret = mr_fs_open(&file, "/dh2/x", MR_O_WRONLY | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create x", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close x", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&dir, "/dh2", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("opendir dh2", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_readdir(&dir, &dirent);
    FS_EXPECT_EQ_INT("readdir x", ret, 1);
    if (ret == 1) {
        FS_EXPECT_EQ_INT("x name", mr_strcmp(dirent.name, "x"), 0);
    }
    FS_EXPECT_EQ_INT("readdir eof", mr_fs_readdir(&dir, &dirent), 0);

    /* Replacing children behind the handle keeps the old position */
    FS_EXPECT_EQ_INT("unlink x", mr_fs_unlink("/dh2/x"), 0);
    ret = mr_fs_open(&file, "/dh2/y", MR_O_WRONLY | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create y", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close y", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("readdir old position", mr_fs_readdir(&dir, &dirent), 0);
    FS_EXPECT_EQ_INT("seek dir restart", mr_fs_lseek(&dir, 0, MR_SEEK_SET), 0);
    ret = mr_fs_readdir(&dir, &dirent);
    FS_EXPECT_EQ_INT("readdir y", ret, 1);
    if (ret == 1) {
        FS_EXPECT_EQ_INT("y name", mr_strcmp(dirent.name, "y"), 0);
    }

    /* Removing the open directory leaves the handle empty but valid */
    FS_EXPECT_EQ_INT("unlink y", mr_fs_unlink("/dh2/y"), 0);
    FS_EXPECT_EQ_INT("rmdir open dir", mr_fs_rmdir("/dh2"), 0);
    path_stat_type(__test_status, "/dh2", -MR_ENOENT, MR_INODE_DIR);
    FS_EXPECT_EQ_INT("readdir removed dir", mr_fs_readdir(&dir, &dirent), 0);
    FS_EXPECT_EQ_INT("closedir removed", mr_fs_close(&dir), 0);

    /* The current working directory can be removed under the process */
    FS_EXPECT_EQ_INT("mkdir doomed", mr_fs_mkdir("/doomed"), 0);
    FS_EXPECT_EQ_INT("chdir doomed", mr_fs_chdir("/doomed"), 0);
    FS_EXPECT_EQ_INT("rmdir cwd", mr_fs_rmdir("/doomed"), 0);
    cwd_ret = mr_fs_getcwd(cwd, sizeof(cwd));
    FS_EXPECT_EQ_INT("getcwd detached", cwd_ret, -MR_ENOENT);
    FS_EXPECT_EQ_INT("relative create detached",
                     mr_fs_open(&file, "rel", MR_O_RDWR | MR_O_CREAT),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("chdir root recover", mr_fs_chdir("/"), 0);
    cwd_ret = mr_fs_getcwd(cwd, sizeof(cwd));
    FS_EXPECT_EQ_INT("getcwd root", cwd_ret, 1);
    if (cwd_ret == 1) {
        MR_TEST_EXPECT_EQ_INT(cwd[0], '/');
    }
_exit:
    /* Close file */
    if (dir.inode) {
        FS_EXPECT_EQ_INT("close dir cleanup", mr_fs_close(&dir), 0);
    }
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_append_interleave) {
    mr_ssize_t io_ret;
    mr_file_t second;
    mr_file_t reader;
    mr_file_t first;
    char buffer[8];
    mr_err_t ret;

    /* Check interleaved appends */
    first = (mr_file_t)MR_FILE_INIT(first);
    second = (mr_file_t)MR_FILE_INIT(second);
    reader = (mr_file_t)MR_FILE_INIT(reader);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Two write-only append handles share the end-of-file selector */
    ret = mr_fs_open(&first, "/app", MR_O_WRONLY | MR_O_APPEND | MR_O_CREAT);
    FS_EXPECT_EQ_INT("open first append", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("append read rejected",
                     mr_fs_read(&first, buffer, sizeof(buffer)), -MR_EBADF);
    FS_EXPECT_EQ_INT("append one", mr_fs_write(&first, "1", 1), 1);
    ret = mr_fs_open(&second, "/app", MR_O_WRONLY | MR_O_APPEND);
    FS_EXPECT_EQ_INT("open second append", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("append two", mr_fs_write(&second, "2", 1), 1);

    /* Seeking an append handle does not move the write point */
    FS_EXPECT_EQ_INT("seek first append", mr_fs_lseek(&first, 0, MR_SEEK_SET),
                     0);
    FS_EXPECT_EQ_INT("append three", mr_fs_write(&first, "3", 1), 1);

    /* An external truncate pulls the append point back */
    ret = mr_fs_open(&reader, "/app", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open truncate handle", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("truncate to one", mr_fs_ftruncate(&reader, 1), 0);
        FS_EXPECT_EQ_INT("close truncate handle", mr_fs_close(&reader), 0);
    }
    FS_EXPECT_EQ_INT("seek before reappend",
                     mr_fs_lseek(&first, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("append four", mr_fs_write(&first, "4", 1), 1);
    FS_EXPECT_EQ_INT("append position", mr_fs_lseek(&first, 0, MR_SEEK_CUR), 2);

    /* Verify the final content */
    ret = mr_fs_open(&reader, "/app", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read app", io_ret, 2);
        if (io_ret == 2) {
            MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "14", 2), 0);
        }
        FS_EXPECT_EQ_INT("close reader", mr_fs_close(&reader), 0);
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close first append", mr_fs_close(&first), 0);
    FS_EXPECT_EQ_INT("close second append", mr_fs_close(&second), 0);
    FS_EXPECT_EQ_INT("unlink app", mr_fs_unlink("/app"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
_exit:
    if (first.inode) {
        FS_EXPECT_EQ_INT("close first cleanup", mr_fs_close(&first), 0);
    }
    if (second.inode) {
        FS_EXPECT_EQ_INT("close second cleanup", mr_fs_close(&second), 0);
    }
    if (reader.inode) {
        FS_EXPECT_EQ_INT("close reader cleanup", mr_fs_close(&reader), 0);
    }
    FS_EXPECT_EQ_INT("umount ramfs cleanup", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_rename_edges) {
    mr_file_t file;
    mr_err_t ret;

    /* Check rename edge cases */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Source file and a source directory with a child */
    ret = mr_fs_open(&file, "/mv", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create mv", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write mv", mr_fs_write(&file, "M", 1), 1);
        FS_EXPECT_EQ_INT("close mv", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("mkdir mv-d", mr_fs_mkdir("/mv-d"), 0);
    ret = mr_fs_open(&file, "/mv-d/inside", MR_O_WRONLY | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create inside", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close inside", mr_fs_close(&file), 0);
    }

    /* Structural rejections */
    FS_EXPECT_EQ_INT("rename dot leaf", mr_fs_rename("/mv", "/mv/."),
                     -MR_EINVAL);
    FS_EXPECT_EQ_INT("rename root leaf", mr_fs_rename("/mv", "/"), -MR_EINVAL);
    FS_EXPECT_EQ_INT("rename missing parent",
                     mr_fs_rename("/mv", "/missing-dir/x"), -MR_ENOENT);
    FS_EXPECT_EQ_INT("rename file over dir", mr_fs_rename("/mv", "/mv-d"),
                     -MR_EEXIST);
    FS_EXPECT_EQ_INT("rename dir over file", mr_fs_rename("/mv-d", "/mv"),
                     -MR_EEXIST);

    /* The same file spelled differently is a no-op */
    FS_EXPECT_EQ_INT("rename noop spelling", mr_fs_rename("/mv", "/./mv"), 0);
    path_stat_type(__test_status, "/mv", 0, MR_INODE_REG);

    /* A nested mount is a different file system */
    FS_EXPECT_EQ_INT("mkdir xmount", mr_fs_mkdir("/xmount"), 0);
    FS_EXPECT_EQ_INT("mount xmount",
                     mr_fs_mount(MR_NULL, "/xmount", "ramfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("rename across mounts", mr_fs_rename("/mv", "/xmount/mv"),
                     -MR_EXDEV);
    path_stat_type(__test_status, "/mv", 0, MR_INODE_REG);
    path_stat_type(__test_status, "/xmount/mv", -MR_ENOENT, MR_INODE_REG);
    FS_EXPECT_EQ_INT("umount xmount", mr_fs_umount("/xmount"), 0);
    FS_EXPECT_EQ_INT("rmdir xmount", mr_fs_rmdir("/xmount"), 0);

    /* Clean up */
    FS_EXPECT_EQ_INT("unlink inside", mr_fs_unlink("/mv-d/inside"), 0);
    FS_EXPECT_EQ_INT("rmdir mv-d", mr_fs_rmdir("/mv-d"), 0);
    FS_EXPECT_EQ_INT("unlink mv", mr_fs_unlink("/mv"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_root_readdir) {
    mr_bool_t found_extra;
    mr_bool_t found_file;
    mr_bool_t found_dir;
    mr_dirent_t dirent;
    mr_file_t file;
    mr_file_t dir;
    mr_err_t ret;

    /* Read root directory */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);
    found_dir = MR_FALSE;
    found_file = MR_FALSE;
    found_extra = MR_FALSE;

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Two root entries of different types */
    FS_EXPECT_EQ_INT("mkdir r-dir", mr_fs_mkdir("/r-dir"), 0);
    ret = mr_fs_open(&file, "/r-file", MR_O_WRONLY | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create r-file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("close r-file", mr_fs_close(&file), 0);
    }

    /* Open the root directory and enumerate everything */
    ret = mr_fs_open(&dir, "/", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("opendir root", ret, 0);
    if (ret == 0) {
        while ((ret = mr_fs_readdir(&dir, &dirent)) > 0) {
            if (mr_strcmp(dirent.name, "r-dir") == 0) {
                found_dir = MR_TRUE;
                FS_EXPECT_EQ_INT("r-dir type", dirent.type, MR_INODE_DIR);
            } else if (mr_strcmp(dirent.name, "r-file") == 0) {
                found_file = MR_TRUE;
                FS_EXPECT_EQ_INT("r-file type", dirent.type, MR_INODE_REG);
            } else {
                found_extra = MR_TRUE;
            }
        }
        FS_EXPECT_EQ_INT("readdir root eof", ret, 0);
        FS_EXPECT_EQ_INT("found r-dir", found_dir, MR_TRUE);
        FS_EXPECT_EQ_INT("found r-file", found_file, MR_TRUE);
        FS_EXPECT_EQ_INT("no unexpected entries", found_extra, MR_FALSE);
        FS_EXPECT_EQ_INT("closedir root", mr_fs_close(&dir), 0);
    }

    /* Clean up */
    FS_EXPECT_EQ_INT("unlink r-file", mr_fs_unlink("/r-file"), 0);
    FS_EXPECT_EQ_INT("rmdir r-dir", mr_fs_rmdir("/r-dir"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, core_churn_heap) {
#if defined(MR_USE_MALLOC)
    mr_heap_info_t before;
    mr_heap_info_t after;
#endif /* defined(MR_USE_MALLOC) */
    mr_file_t file;
    char path[64];
    int i;
    mr_err_t ret;

    /* Init test state */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Snapshot the heap before the test owns any allocation */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Alternate short (inline) and long (heap) dentry names with files
     * and directories, removing everything in each cycle */
    for (i = 0; i < CORE_CHURN_CYCLES; i++) {
        mr_snprintf(path, sizeof(path), "/c-%d", i);
        ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
        FS_EXPECT_EQ_INT("create churn short", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        FS_EXPECT_EQ_INT("write churn short", mr_fs_write(&file, "x", 1), 1);
        FS_EXPECT_EQ_INT("close churn short", mr_fs_close(&file), 0);

        mr_snprintf(path, sizeof(path),
                    "/c-long-0123456789abcdef0123456789abcdef-%d", i);
        ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
        FS_EXPECT_EQ_INT("create churn long", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        FS_EXPECT_EQ_INT("close churn long", mr_fs_close(&file), 0);
        FS_EXPECT_EQ_INT("unlink churn long", mr_fs_unlink(path), 0);

        mr_snprintf(path, sizeof(path), "/c-%d", i);
        FS_EXPECT_EQ_INT("mkdir churn", mr_fs_mkdir("/c-dir"), 0);
        FS_EXPECT_EQ_INT("rmdir churn", mr_fs_rmdir("/c-dir"), 0);
        FS_EXPECT_EQ_INT("unlink churn short", mr_fs_unlink(path), 0);
    }
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close churn cleanup", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    after = mr_heap_information(MR_TRUE);
    FS_EXPECT_EQ_INT("churn heap restored",
                     after.used_bytes == before.used_bytes, MR_TRUE);
    FS_EXPECT_EQ_INT("churn heap total kept",
                     after.total_bytes == before.total_bytes, MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

#endif /* defined(MR_USE_FS_RAMFS) */

MR_TEST(fs, file_helpers) {
    mr_inode_t inode;
    mr_file_t file;
    mr_err_t ret;

    /* A fresh handle reports closed and reopenable */
    mr_file_init(&file);
    FS_EXPECT_EQ_INT("fresh file closed", mr_file_is_open(&file), MR_FALSE);
    FS_EXPECT_EQ_INT("close fresh file", mr_fs_close(&file), -MR_EBADF);

    /* Binding an inode makes the handle report open */
    ret = mr_inode_init(&inode, MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("inode init", ret, 0);
    inode.size = 7;
    file.inode = &inode;
    FS_EXPECT_EQ_INT("bound file open", mr_file_is_open(&file), MR_TRUE);

    /* The append selector only moves to EOF for append handles */
    file.pos = 1;
    file.flags = 0;
    mr_file_apply_append(&file);
    FS_EXPECT_EQ_INT("non-append position kept", file.pos, 1);
    file.flags = MR_O_APPEND;
    mr_file_apply_append(&file);
    FS_EXPECT_EQ_INT("append position at EOF", file.pos, 7);

    /* Reinit clears the binding and the position */
    mr_file_init(&file);
    FS_EXPECT_EQ_INT("reinit file closed", mr_file_is_open(&file), MR_FALSE);
    FS_EXPECT_EQ_INT("reinit position", file.pos, 0);
    return;
}

/* Fault-injecting backends exercise file API dispatch and cleanup. */
/* Mock FS behavior flags */
typedef struct mock_error_context {
    mr_size_t lookup_calls;
    mr_size_t create_calls;
    mr_size_t destroy_calls;
    mr_bool_t lookup_null;
    mr_bool_t create_wrong_type;
    mr_bool_t trunc_error;
} mock_error_context_t;

static mock_error_context_t *__mock_ctx;

static mr_err_t mock_error_inode_create(mr_inode_t *dir, const char *name,
                                        mr_inode_type_t type, mr_inode_t **out);
static mr_err_t mock_error_inode_lookup(mr_inode_t *dir, const char *name,
                                        mr_inode_t **out);
static mr_err_t mock_error_inode_stat(mr_inode_t *inode, mr_stat_t *stat);
static mr_err_t mock_error_inode_truncate(mr_inode_t *inode, mr_file_t *file,
                                          mr_int64_t length);
static void mock_error_inode_destroy(mr_inode_t *inode);
static mr_ssize_t mock_error_file_read(mr_file_t *file, void *buf,
                                       mr_size_t size);
static mr_ssize_t mock_error_file_write(mr_file_t *file, const void *buf,
                                        mr_size_t size);
static mr_err_t mock_error_mount(mr_sblock_t *sb, const char *source, int flags,
                                 void *data);

static const mr_inode_ops_t __mock_error_inode_ops = {
    .create = mock_error_inode_create,
    .lookup = mock_error_inode_lookup,
    .stat = mock_error_inode_stat,
    .truncate = mock_error_inode_truncate,
    .destroy = mock_error_inode_destroy,
};

static const mr_file_ops_t __mock_error_file_ops = {
    .read = mock_error_file_read,
    .write = mock_error_file_write,
};

static mr_file_system_t __mock_error_fs
    = MR_FILE_SYSTEM_INIT("errfs", mock_error_mount, MR_NULL);

static mr_err_t mock_error_inode_create(mr_inode_t *dir, const char *name,
                                        mr_inode_type_t type,
                                        mr_inode_t **out) {
    mock_error_context_t *context;
    mr_inode_type_t actual_type;
    mr_inode_t *inode;

    context = dir->sb->priv;

    MR_IGNORE(name);

    *out = MR_NULL;
    context->create_calls++;

    actual_type = type;
    if (context->create_wrong_type && (type == MR_INODE_DIR)) {
        actual_type = MR_INODE_REG;
    }
    inode = mr_inode_create(actual_type, &__mock_error_inode_ops,
                            &__mock_error_file_ops, MR_NULL);
    if (!inode) {
        return -MR_ENOMEM;
    }
    *out = inode;
    return 0;
}

static mr_err_t mock_error_inode_lookup(mr_inode_t *dir, const char *name,
                                        mr_inode_t **out) {
    mock_error_context_t *context;
    mr_inode_t *inode;

    context = dir->sb->priv;

    *out = MR_NULL;
    context->lookup_calls++;

    if (context->lookup_null) {
        return 0;
    }
    if (mr_strcmp(name, "ghost") != 0) {
        return -MR_ENOENT;
    }
    inode = mr_inode_create(MR_INODE_REG, &__mock_error_inode_ops,
                            &__mock_error_file_ops, MR_NULL);
    if (!inode) {
        return -MR_ENOMEM;
    }
    *out = inode;
    return 0;
}

static mr_err_t mock_error_inode_stat(mr_inode_t *inode, mr_stat_t *stat) {
    stat->type = inode->type;
    stat->mode = 0;
    stat->size = inode->size;
    return 0;
}

static mr_err_t mock_error_inode_truncate(mr_inode_t *inode, mr_file_t *file,
                                          mr_int64_t length) {
    mock_error_context_t *context;

    context = inode->sb->priv;

    MR_IGNORE(file);

    if (context->trunc_error) {
        return -MR_EIO;
    }
    inode->size = length;
    return 0;
}

static void mock_error_inode_destroy(mr_inode_t *inode) {
    MR_IGNORE(inode);

    if (__mock_ctx) {
        __mock_ctx->destroy_calls++;
    }
}

static mr_ssize_t mock_error_file_read(mr_file_t *file, void *buf,
                                       mr_size_t size) {
    MR_IGNORE(buf);

    file->pos += (mr_int64_t)size;
    if (file->pos > file->inode->size) {
        file->pos = file->inode->size;
    }
    return (mr_ssize_t)size;
}

static mr_ssize_t mock_error_file_write(mr_file_t *file, const void *buf,
                                        mr_size_t size) {
    MR_IGNORE(buf);

    file->pos += (mr_int64_t)size;
    if (file->pos > file->inode->size) {
        file->inode->size = file->pos;
    }
    return (mr_ssize_t)size;
}

static mr_err_t mock_error_mount(mr_sblock_t *sb, const char *source, int flags,
                                 void *data) {
    mock_error_context_t *context;

    MR_IGNORE(source);
    MR_IGNORE(flags);
    MR_IGNORE(data);

    sb->root = mr_inode_create(MR_INODE_DIR, &__mock_error_inode_ops,
                               &__mock_error_file_ops, MR_NULL);
    if (!sb->root) {
        return -MR_ENOMEM;
    }
    context = mr_malloc(sizeof(mock_error_context_t));
    if (!context) {
        return -MR_ENOMEM;
    }
    mr_memset(context, 0, sizeof(mock_error_context_t));
    sb->priv = context;
    __mock_ctx = context;
    return 0;
}

MR_TEST(fs, mock_errors) {
    mock_error_context_t *context;
    mr_file_t file;
    char buffer[8];
    mr_stat_t stat;
    mr_err_t ret;

    /* Check mock errors */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Register the mock FS */
    FS_EXPECT_EQ_INT("register errfs",
                     mr_file_system_register(&__mock_error_fs), 0);

    /* Mount the mock FS */
    ret = fs_test_mount_root("errfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount errfs", ret, 0);
    if (ret != 0) {
        return;
    }
    context = __mock_ctx;

    /* A cache miss is filled by lookup. Closing the stat handle drops the
     * last reference, so the lookup-filled dentry is released */
    FS_EXPECT_EQ_INT("stat ghost", fs_test_stat("/ghost", &stat), 0);
    FS_EXPECT_EQ_INT("ghost lookup calls", (mr_int64_t)context->lookup_calls,
                     1);
    FS_EXPECT_EQ_INT("destroy after stat close",
                     (mr_int64_t)context->destroy_calls, 1);

    /* The next open cannot reuse a pinned dentry and looks up again */
    FS_EXPECT_EQ_INT("stat ghost again", fs_test_stat("/ghost", &stat), 0);
    FS_EXPECT_EQ_INT("ghost lookup again", (mr_int64_t)context->lookup_calls,
                     2);
    FS_EXPECT_EQ_INT("destroy after second stat",
                     (mr_int64_t)context->destroy_calls, 2);

    /* Read/write through the mock op layers, incl. stat callback */
    ret = mr_fs_open(&file, "/data", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("open errfs data", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("write errfs data", mr_fs_write(&file, "abc", 3), 3);
        FS_EXPECT_EQ_INT("truncate errfs data 4", mr_fs_ftruncate(&file, 4), 0);
        FS_EXPECT_EQ_INT("read errfs data", mr_fs_read(&file, buffer, 0), 0);
        ret = mr_fs_fstat(&file, &stat);
        FS_EXPECT_EQ_INT("stat errfs data", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("errfs data size", stat.size, 4);
        }
        FS_EXPECT_EQ_INT("close errfs data", mr_fs_close(&file), 0);
    }

    /* O_TRUNC failure after open must not leave the handle open */
    context->trunc_error = MR_TRUE;
    ret = mr_fs_open(&file, "/data", MR_O_RDWR | MR_O_TRUNC);
    context->trunc_error = MR_FALSE;
    FS_EXPECT_EQ_INT("open trunc fail", ret, -MR_EIO);
    FS_EXPECT_EQ_INT("trunc fail handle closed", file.inode == MR_NULL,
                     MR_TRUE);
    FS_EXPECT_EQ_INT("stat after trunc fail", fs_test_stat("/data", &stat), 0);
    FS_EXPECT_EQ_INT("size after trunc fail", stat.size, 4);

    /* Rename/unlink stay within the dentry namespace layer */
    FS_EXPECT_EQ_INT("mkdir errfs dir", mr_fs_mkdir("/dir"), 0);
    FS_EXPECT_EQ_INT("rename dir", mr_fs_rename("/dir", "/dir2"), 0);
    FS_EXPECT_EQ_INT("rmdir dir2", mr_fs_rmdir("/dir2"), 0);
    FS_EXPECT_EQ_INT("umount errfs", mr_fs_umount("/"), 0);

    /* A create callback returning the wrong inode type -> -MR_EINVAL */
    ret = fs_test_mount_root("errfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount wrong-type", ret, 0);
    if (ret == 0) {
        context = __mock_ctx;
        context->create_wrong_type = MR_TRUE;
        FS_EXPECT_EQ_INT("create wrong type", mr_fs_mkdir("/bad"), -MR_EINVAL);
        FS_EXPECT_EQ_INT("wrong type umount", mr_fs_umount("/"), 0);
    }

    /* A lookup callback returning a NULL inode -> -MR_EINVAL */
    ret = fs_test_mount_root("errfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount bad-lookup", ret, 0);
    if (ret == 0) {
        context = __mock_ctx;
        context->lookup_null = MR_TRUE;
        FS_EXPECT_EQ_INT("open bad lookup", fs_test_stat("/ghost", &stat),
                         -MR_EINVAL);
        FS_EXPECT_EQ_INT("bad lookup umount", mr_fs_umount("/"), 0);
    }

    /* Final mount/umount round */
    ret = fs_test_mount_root("errfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("remount errfs final", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("errfs final umount", mr_fs_umount("/"), 0);
    }
    return;
}
/* Custom node creation and create fallback. */
#define MKNOD_FS_NAME_MAX (16)

typedef struct mknod_fs_context {
    mr_inode_t *last_inode;
    void *last_priv;
    char last_name[MKNOD_FS_NAME_MAX];
    mr_inode_type_t last_type;
    mr_size_t create_calls;
    mr_size_t mknod_calls;
    mr_size_t destroy_calls;
    mr_bool_t mknod_error;
} mknod_fs_context_t;

static mknod_fs_context_t *__mknod_fs_context;

static mr_err_t mknod_fs_inode_create(mr_inode_t *dir, const char *name,
                                      mr_inode_type_t type, mr_inode_t **out);
static mr_err_t mknod_fs_inode_mknod(mr_inode_t *dir, const char *name,
                                     mr_inode_type_t type, void *priv,
                                     mr_inode_t **out);
static void mknod_fs_inode_destroy(mr_inode_t *inode);
static mr_err_t mknod_fs_mount(mr_sblock_t *sb, const char *source, int flags,
                               void *data);

static mr_err_t mknod_fs_inode_create_only(mr_inode_t *dir, const char *name,
                                           mr_inode_type_t type,
                                           mr_inode_t **out);
static mr_err_t mknod_fs_create_only_mount(mr_sblock_t *sb, const char *source,
                                           int flags, void *data);

static const mr_inode_ops_t __mknod_fs_root_inode_ops = {
    .create = mknod_fs_inode_create,
    .mknod = mknod_fs_inode_mknod,
};

static const mr_inode_ops_t __mknod_fs_create_only_root_ops = {
    .create = mknod_fs_inode_create_only,
};

static const mr_inode_ops_t __mknod_fs_node_inode_ops = {
    .destroy = mknod_fs_inode_destroy,
};

static const mr_file_ops_t __mknod_fs_file_ops;

static mr_file_system_t __mknod_fs
    = MR_FILE_SYSTEM_INIT("mknodfs", mknod_fs_mount, MR_NULL);
static mr_file_system_t __mknod_create_only_fs
    = MR_FILE_SYSTEM_INIT("mknodcreatefs", mknod_fs_create_only_mount, MR_NULL);

static mr_err_t mknod_fs_inode_create(mr_inode_t *dir, const char *name,
                                      mr_inode_type_t type, mr_inode_t **out) {
    mknod_fs_context_t *context;

    context = dir->sb->priv;

    MR_IGNORE(name);
    MR_IGNORE(type);

    /* Record an unexpected mknod fallback */
    context->create_calls++;
    *out = MR_NULL;
    return -MR_ENOSYS;
}

static mr_err_t mknod_fs_inode_create_only(mr_inode_t *dir, const char *name,
                                           mr_inode_type_t type,
                                           mr_inode_t **out) {
    mknod_fs_context_t *context;
    mr_inode_t *inode;

    context = dir->sb->priv;

    /* Record that VFS fell back to create */
    *out = MR_NULL;
    context->create_calls++;
    context->last_type = type;
    mr_strncpy(context->last_name, name, sizeof(context->last_name) - 1);
    context->last_name[sizeof(context->last_name) - 1] = '\0';

    /* Create does not receive priv, so the inode cannot borrow it */
    inode = mr_inode_create(type, &__mknod_fs_node_inode_ops,
                            &__mknod_fs_file_ops, MR_NULL);
    if (!inode) {
        return -MR_ENOMEM;
    }
    context->last_inode = inode;
    *out = inode;
    return 0;
}

static mr_err_t mknod_fs_inode_mknod(mr_inode_t *dir, const char *name,
                                     mr_inode_type_t type, void *priv,
                                     mr_inode_t **out) {
    mknod_fs_context_t *context;
    mr_inode_t *inode;

    context = dir->sb->priv;

    /* Record callback parameters */
    *out = MR_NULL;
    context->mknod_calls++;
    context->last_priv = priv;
    context->last_type = type;
    mr_strncpy(context->last_name, name, sizeof(context->last_name) - 1);
    context->last_name[sizeof(context->last_name) - 1] = '\0';

    /* Inject callback failure */
    if (context->mknod_error) {
        return -MR_EIO;
    }

    /* Create node inode */
    inode = mr_inode_create(type, &__mknod_fs_node_inode_ops,
                            &__mknod_fs_file_ops, priv);
    if (!inode) {
        return -MR_ENOMEM;
    }
    context->last_inode = inode;
    *out = inode;
    return 0;
}

static void mknod_fs_inode_destroy(mr_inode_t *inode) {
    if (__mknod_fs_context) {
        __mknod_fs_context->destroy_calls++;
        if (__mknod_fs_context->last_inode == inode) {
            __mknod_fs_context->last_inode = MR_NULL;
        }
    }
}

static mr_err_t mknod_fs_mount(mr_sblock_t *sb, const char *source, int flags,
                               void *data) {
    mknod_fs_context_t *context;
    mr_inode_t *root;

    context = data;

    MR_IGNORE(source);
    MR_IGNORE(flags);

    /* Check mount data */
    if (!context) {
        return -MR_EINVAL;
    }

    /* Create root inode */
    root = mr_inode_create(MR_INODE_DIR, &__mknod_fs_root_inode_ops, MR_NULL,
                           MR_NULL);
    if (!root) {
        return -MR_ENOMEM;
    }
    sb->priv = context;
    sb->root = root;
    __mknod_fs_context = context;
    return 0;
}

static mr_err_t mknod_fs_create_only_mount(mr_sblock_t *sb, const char *source,
                                           int flags, void *data) {
    mknod_fs_context_t *context;
    mr_inode_t *root;

    context = data;

    MR_IGNORE(source);
    MR_IGNORE(flags);

    /* Check mount data */
    if (!context) {
        return -MR_EINVAL;
    }

    /* Create root inode without a mknod callback */
    root = mr_inode_create(MR_INODE_DIR, &__mknod_fs_create_only_root_ops,
                           MR_NULL, MR_NULL);
    if (!root) {
        return -MR_ENOMEM;
    }
    sb->priv = context;
    sb->root = root;
    __mknod_fs_context = context;
    return 0;
}

static void mknod_fs_stat_expect(volatile mr_uint32_t *__test_status,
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

MR_TEST(fs, mknod) {
    mknod_fs_context_t fallback_context;
    mknod_fs_context_t context;
    mr_file_t fallback_file;

    /* Init test data */
    fallback_context = (mknod_fs_context_t){0};
    context = (mknod_fs_context_t){0};
    fallback_file = (mr_file_t)MR_FILE_INIT(fallback_file);

#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    int object;
    mr_err_t ret;

    /* Register test filesystems */
    ret = mr_file_system_register(&__mknod_create_only_fs);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_file_system_register(&__mknod_fs);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Record heap state */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    /* Fall back to create when mknod is not implemented */
    ret = fs_test_mount_root("mknodcreatefs", 0, &fallback_context);
    FS_EXPECT_EQ_INT("mknod mount create-only fs", ret, 0);
    if (ret == 0) {
        ret = mr_fs_mknod("/fallback", MR_INODE_CHR, &object);
        FS_EXPECT_EQ_INT("fallback mknod to create", ret, 0);
        if (ret == 0) {
            mknod_fs_stat_expect(__test_status, "/fallback", 0, MR_INODE_CHR);
            ret = mr_fs_open(&fallback_file, "/fallback", MR_O_RDONLY);
            FS_EXPECT_EQ_INT("open fallback node", ret, 0);
            if (ret == 0) {
                FS_EXPECT_EQ_INT("fallback ignored private data",
                                 fallback_file.inode->priv != &object, MR_TRUE);
                FS_EXPECT_EQ_INT("close fallback node",
                                 mr_fs_close(&fallback_file), 0);
            }
            FS_EXPECT_EQ_INT("unlink fallback node", mr_fs_unlink("/fallback"),
                             0);
        }
        FS_EXPECT_EQ_INT("mknod umount create-only fs", mr_fs_umount("/"), 0);
        __mknod_fs_context = MR_NULL;
    }

    /* Mount test filesystem */
    ret = fs_test_mount_root("mknodfs", 0, &context);
    FS_EXPECT_EQ_INT("mount mknodfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Reject requests before invoking the filesystem */
    FS_EXPECT_EQ_INT("reject invalid mknod type",
                     mr_fs_mknod("/invalid", MR_INODE_NONE, &object),
                     -MR_EINVAL);
    FS_EXPECT_EQ_INT("reject missing mknod parent",
                     mr_fs_mknod("/missing/node", MR_INODE_CHR, &object),
                     -MR_ENOENT);
    FS_EXPECT_EQ_SIZE("mknod callback not called", context.mknod_calls, 0);
    FS_EXPECT_EQ_SIZE("create callback not called", context.create_calls, 0);

    /* Roll back callback failure */
    context.mknod_error = MR_TRUE;
    ret = mr_fs_mknod("/failed", MR_INODE_CHR, &object);
    context.mknod_error = MR_FALSE;
    FS_EXPECT_EQ_INT("propagate mknod error", ret, -MR_EIO);
    mknod_fs_stat_expect(__test_status, "/failed", -MR_ENOENT, MR_INODE_NONE);
    FS_EXPECT_EQ_SIZE("failed mknod callback count", context.mknod_calls, 1);
    FS_EXPECT_EQ_SIZE("failed mknod did not fall back", context.create_calls,
                      0);

    /* Publish a node */
    ret = mr_fs_mknod("/node", MR_INODE_CHR, &object);
    FS_EXPECT_EQ_INT("create mknod node", ret, 0);
    FS_EXPECT_EQ_SIZE("mknod callback count", context.mknod_calls, 2);
    FS_EXPECT_EQ_INT("mknod private data", context.last_priv == &object,
                     MR_TRUE);
    FS_EXPECT_EQ_INT("mknod inode type", context.last_type, MR_INODE_CHR);
    FS_EXPECT_EQ_INT(
        "mknod inode private data",
        context.last_inode && (context.last_inode->priv == &object), MR_TRUE);
    FS_EXPECT_EQ_INT("mknod inode super-block",
                     context.last_inode && (context.last_inode->sb != MR_NULL),
                     MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(context.last_name, "node"), 0);
    mknod_fs_stat_expect(__test_status, "/node", 0, MR_INODE_CHR);

    /* Reject duplicate names before invoking the filesystem */
    FS_EXPECT_EQ_INT("reject duplicate mknod",
                     mr_fs_mknod("/node", MR_INODE_BLK, MR_NULL), -MR_EEXIST);
    FS_EXPECT_EQ_SIZE("duplicate mknod callback count", context.mknod_calls, 2);

    /* Rename and remove without optional filesystem callbacks */
    FS_EXPECT_EQ_INT("rename mknod node", mr_fs_rename("/node", "/renamed"), 0);
    mknod_fs_stat_expect(__test_status, "/node", -MR_ENOENT, MR_INODE_NONE);
    mknod_fs_stat_expect(__test_status, "/renamed", 0, MR_INODE_CHR);
    FS_EXPECT_EQ_INT("unlink mknod node", mr_fs_unlink("/renamed"), 0);
    mknod_fs_stat_expect(__test_status, "/renamed", -MR_ENOENT, MR_INODE_NONE);
    FS_EXPECT_EQ_SIZE("destroy mknod inode", context.destroy_calls, 1);
    FS_EXPECT_EQ_INT("clear mknod inode", context.last_inode == MR_NULL,
                     MR_TRUE);

    /* Unmount test filesystem */
    FS_EXPECT_EQ_INT("umount mknodfs", mr_fs_umount("/"), 0);
    __mknod_fs_context = MR_NULL;
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    FS_EXPECT_EQ_SIZE("mknod heap restored", heap_after.used_bytes,
                      heap_before.used_bytes);
#endif /* defined(MR_USE_MALLOC) */
    return;
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) */
