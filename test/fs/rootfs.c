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
#include "expect.h"
#include <mrX/test/fs/fs_test.h>

static void rootfs_stat_expect(volatile mr_uint32_t *__test_status,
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

static void rootfs_directory_expect(volatile mr_uint32_t *__test_status) {
    mr_bool_t found_services;
    mr_bool_t found_console;
    mr_bool_t found_config;
    mr_file_t directory;
    mr_dirent_t dirent;
    mr_err_t ret;

    directory = (mr_file_t)MR_FILE_INIT(directory);
    found_services = MR_FALSE;
    found_console = MR_FALSE;
    found_config = MR_FALSE;

    /* Open the directory */
    ret = mr_fs_open(&directory, "/system", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("open rootfs directory", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Enumerate structural nodes */
    while ((ret = mr_fs_readdir(&directory, &dirent)) > 0) {
        if ((mr_strcmp(dirent.name, "services") == 0)
            && (dirent.type == MR_INODE_DIR)) {
            found_services = MR_TRUE;
        } else if ((mr_strcmp(dirent.name, "console") == 0)
                   && (dirent.type == MR_INODE_CHR)) {
            found_console = MR_TRUE;
        } else if ((mr_strcmp(dirent.name, "config") == 0)
                   && (dirent.type == MR_INODE_REG)) {
            found_config = MR_TRUE;
        }
    }
    FS_EXPECT_EQ_INT("finish rootfs readdir", ret, 0);
    FS_EXPECT_EQ_INT("find rootfs services", found_services, MR_TRUE);
    FS_EXPECT_EQ_INT("find rootfs console", found_console, MR_TRUE);
    FS_EXPECT_EQ_INT("find rootfs config", found_config, MR_TRUE);
    FS_EXPECT_EQ_INT("close rootfs directory", mr_fs_close(&directory), 0);
    return;
}

MR_TEST(fs, rootfs) {
    mr_file_t file;

    /* Check RootFS operations */
    file = (mr_file_t)MR_FILE_INIT(file);

#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    char buffer[4];
    int metadata;
    mr_err_t ret;

    /* Record heap state and mount RootFS */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Build a namespace tree */
    FS_EXPECT_EQ_INT("mkdir rootfs system", mr_fs_mkdir("/system"), 0);
    FS_EXPECT_EQ_INT("mkdir rootfs services", mr_fs_mkdir("/system/services"),
                     0);
    FS_EXPECT_EQ_INT("mknod rootfs config",
                     mr_fs_mknod("/system/config", MR_INODE_REG, &metadata), 0);
    FS_EXPECT_EQ_INT("mknod rootfs console",
                     mr_fs_mknod("/system/console", MR_INODE_CHR, MR_NULL), 0);
    rootfs_stat_expect(__test_status, "/system", 0, MR_INODE_DIR);
    rootfs_stat_expect(__test_status, "/system/services", 0, MR_INODE_DIR);
    rootfs_stat_expect(__test_status, "/system/config", 0, MR_INODE_REG);
    rootfs_stat_expect(__test_status, "/system/console", 0, MR_INODE_CHR);
    rootfs_directory_expect(__test_status);

    /* Nodes can be opened, but contain no file data */
    ret = mr_fs_open(&file, "/system/config", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open rootfs node", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("rootfs node private data",
                         file.inode->priv == &metadata, MR_TRUE);
        FS_EXPECT_EQ_INT("reject rootfs read",
                         mr_fs_read(&file, buffer, sizeof(buffer)), -MR_ENOSYS);
        FS_EXPECT_EQ_INT("reject rootfs write",
                         mr_fs_write(&file, buffer, sizeof(buffer)),
                         -MR_ENOSYS);
        FS_EXPECT_EQ_INT("reject rootfs truncate", mr_fs_ftruncate(&file, 0),
                         -MR_ENOSYS);
        FS_EXPECT_EQ_INT("close rootfs node", mr_fs_close(&file), 0);
    }

    /* Check node creation */
    FS_EXPECT_EQ_INT("mknod rootfs directory",
                     mr_fs_mknod("/system/devices", MR_INODE_DIR, MR_NULL), 0);
    rootfs_stat_expect(__test_status, "/system/devices", 0, MR_INODE_DIR);

    /* Nested RootFS can be mounted and unmounted */
    FS_EXPECT_EQ_INT("mkdir rootfs mount", mr_fs_mkdir("/system/mnt"), 0);
    FS_EXPECT_EQ_INT("mount nested rootfs",
                     mr_fs_mount(MR_NULL, "/system/mnt", "rootfs", 0, MR_NULL),
                     0);
    FS_EXPECT_EQ_INT("mkdir nested rootfs", mr_fs_mkdir("/system/mnt/child"),
                     0);
    rootfs_stat_expect(__test_status, "/system/mnt/child", 0, MR_INODE_DIR);
    FS_EXPECT_EQ_INT("umount nested rootfs", mr_fs_umount("/system/mnt"), 0);

    /* Generic file creation is not a RootFS operation */
    FS_EXPECT_EQ_INT("reject rootfs file create",
                     mr_fs_open(&file, "/created", MR_O_RDWR | MR_O_CREAT),
                     -MR_ENOSYS);
    rootfs_stat_expect(__test_status, "/created", -MR_ENOENT, MR_INODE_NONE);
    FS_EXPECT_EQ_INT(
        "reject rootfs truncate open",
        mr_fs_open(&file, "/system/config", MR_O_WRONLY | MR_O_TRUNC),
        -MR_ENOSYS);

    /* Rename and remove structural nodes */
    FS_EXPECT_EQ_INT("rmdir rootfs devices", mr_fs_rmdir("/system/devices"), 0);
    FS_EXPECT_EQ_INT("rmdir rootfs mount point", mr_fs_rmdir("/system/mnt"), 0);
    FS_EXPECT_EQ_INT("rename rootfs node",
                     mr_fs_rename("/system/config", "/system/settings"), 0);
    rootfs_stat_expect(__test_status, "/system/config", -MR_ENOENT,
                       MR_INODE_NONE);
    rootfs_stat_expect(__test_status, "/system/settings", 0, MR_INODE_REG);
    FS_EXPECT_EQ_INT("reject nonempty rootfs directory", mr_fs_rmdir("/system"),
                     -MR_ENOTEMPTY);
    FS_EXPECT_EQ_INT("unlink rootfs settings", mr_fs_unlink("/system/settings"),
                     0);
    FS_EXPECT_EQ_INT("unlink rootfs console", mr_fs_unlink("/system/console"),
                     0);
    FS_EXPECT_EQ_INT("rmdir rootfs services", mr_fs_rmdir("/system/services"),
                     0);
    FS_EXPECT_EQ_INT("rmdir rootfs system", mr_fs_rmdir("/system"), 0);

    /* Unmount and verify all namespace allocations were released */
    FS_EXPECT_EQ_INT("umount rootfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    FS_EXPECT_EQ_INT("rootfs heap restored",
                     heap_after.used_bytes == heap_before.used_bytes, MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

MR_TEST(fs, rootfs_deep_mount_twice) {
    mr_err_t ret;

    /* Mount RootFS at the namespace root */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Mounting another super block over the root is refused */
    FS_EXPECT_EQ_INT("repeat root mount",
                     mr_fs_mount_root(MR_NULL, "rootfs", 0, MR_NULL),
                     -MR_EBUSY);

    /* The same rule applies to a nested RootFS mount point */
    FS_EXPECT_EQ_INT("mkdir mount dir", mr_fs_mkdir("/rf-m"), 0);
    FS_EXPECT_EQ_INT("mount nested rootfs",
                     mr_fs_mount(MR_NULL, "/rf-m", "rootfs", 0, MR_NULL), 0);
    FS_EXPECT_EQ_INT("repeat nested mount",
                     mr_fs_mount(MR_NULL, "/rf-m", "rootfs", 0, MR_NULL),
                     -MR_EBUSY);
    FS_EXPECT_EQ_INT("mkdir nested child", mr_fs_mkdir("/rf-m/child"), 0);
    rootfs_stat_expect(__test_status, "/rf-m/child", 0, MR_INODE_DIR);
    FS_EXPECT_EQ_INT("umount nested rootfs", mr_fs_umount("/rf-m"), 0);
    FS_EXPECT_EQ_INT("rmdir mount dir", mr_fs_rmdir("/rf-m"), 0);

    /* Best-effort teardown so a failure never blocks the root unmount */
    mr_fs_umount("/rf-m");
    mr_fs_rmdir("/rf-m");
    FS_EXPECT_EQ_INT("umount rootfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, rootfs_deep_fifo_mknod) {
    mr_file_t file;
    mr_stat_t stat;
    char buffer[4];
    mr_err_t ret;

    /* Check RootFS fifo mknod */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RootFS */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* mknod accepts a FIFO type even though RootFS has no file hooks */
    FS_EXPECT_EQ_INT("mkdir device dir", mr_fs_mkdir("/rf-dev"), 0);
    FS_EXPECT_EQ_INT("mknod fifo", mr_fs_mkfifo("/rf-dev/pipe"), 0);
    ret = fs_test_stat("/rf-dev/pipe", &stat);
    FS_EXPECT_EQ_INT("stat fifo node", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("fifo node type", stat.type, MR_INODE_FIFO);
        FS_EXPECT_EQ_INT("fifo node size", stat.size, 0);
    }

    /* The node opens but every data operation is unsupported */
    ret = mr_fs_open(&file, "/rf-dev/pipe", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open fifo node", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("read fifo node",
                         mr_fs_read(&file, buffer, sizeof(buffer)), -MR_ENOSYS);
        FS_EXPECT_EQ_INT("write fifo node",
                         mr_fs_write(&file, buffer, sizeof(buffer)),
                         -MR_ENOSYS);
        FS_EXPECT_EQ_INT("seek fifo node", mr_fs_lseek(&file, 4, MR_SEEK_SET),
                         4);
        FS_EXPECT_EQ_INT("truncate fifo node", mr_fs_ftruncate(&file, 0),
                         -MR_EINVAL);
        FS_EXPECT_EQ_INT("sync fifo node", mr_fs_fsync(&file), -MR_ENOSYS);
        FS_EXPECT_EQ_INT("ioctl fifo node", mr_fs_ioctl(&file, 1, MR_NULL),
                         -MR_ENOSYS);
        FS_EXPECT_EQ_INT("close fifo node", mr_fs_close(&file), 0);
    }

    /* The node removes like any other namespace entry */
    FS_EXPECT_EQ_INT("unlink fifo node", mr_fs_unlink("/rf-dev/pipe"), 0);
    FS_EXPECT_EQ_INT("rmdir device dir", mr_fs_rmdir("/rf-dev"), 0);
    FS_EXPECT_EQ_INT("umount rootfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, rootfs_deep_node_ops) {
#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    mr_file_t file;
    mr_file_t dir;
    mr_dirent_t dirent;
    mr_stat_t stat;
    int metadata;
    mr_bool_t found;
    mr_bool_t extra;
    mr_err_t ret;

    /* Init test state */
    file = (mr_file_t)MR_FILE_INIT(file);
    dir = (mr_file_t)MR_FILE_INIT(dir);
    found = MR_FALSE;
    extra = MR_FALSE;

    /* Snapshot the heap and mount RootFS */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* A fresh RootFS root enumerates as empty */
    ret = mr_fs_open(&dir, "/", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("open rootfs root", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("root empty", mr_fs_readdir(&dir, &dirent), 0);
        FS_EXPECT_EQ_INT("close rootfs root", mr_fs_close(&dir), 0);
    }

    /* Exactly one entry appears after a creation */
    FS_EXPECT_EQ_INT("mkdir node dir", mr_fs_mkdir("/rf-node"), 0);
    ret = mr_fs_open(&dir, "/", MR_O_RDONLY | MR_O_DIRECTORY);
    FS_EXPECT_EQ_INT("reopen rootfs root", ret, 0);
    if (ret == 0) {
        while ((ret = mr_fs_readdir(&dir, &dirent)) > 0) {
            if ((mr_strcmp(dirent.name, "rf-node") == 0)
                && (dirent.type == MR_INODE_DIR)) {
                found = MR_TRUE;
            } else {
                extra = MR_TRUE;
            }
        }
        FS_EXPECT_EQ_INT("finish readdir", ret, 0);
        FS_EXPECT_EQ_INT("found node dir", found, MR_TRUE);
        FS_EXPECT_EQ_INT("no unexpected entries", extra, MR_FALSE);
        FS_EXPECT_EQ_INT("close rootfs root", mr_fs_close(&dir), 0);
    }

    /* A mknod node keeps its private pointer and reports generic status */
    FS_EXPECT_EQ_INT("mknod reg node",
                     mr_fs_mknod("/rf-node/data", MR_INODE_REG, &metadata), 0);
    ret = mr_fs_open(&file, "/rf-node/data", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open reg node", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("reg node private", file.inode->priv == &metadata,
                         MR_TRUE);
        FS_EXPECT_EQ_INT("seek reg node end",
                         mr_fs_lseek(&file, 0, MR_SEEK_END), 0);
        FS_EXPECT_EQ_INT("seek reg node set",
                         mr_fs_lseek(&file, 7, MR_SEEK_SET), 7);
        FS_EXPECT_EQ_INT("seek reg node cur",
                         mr_fs_lseek(&file, 0, MR_SEEK_CUR), 7);
        ret = mr_fs_fstat(&file, &stat);
        FS_EXPECT_EQ_INT("stat reg node", ret, 0);
        if (ret == 0) {
            FS_EXPECT_EQ_INT("reg node size", stat.size, 0);
            FS_EXPECT_EQ_INT("reg node type", stat.type, MR_INODE_REG);
        }
        FS_EXPECT_EQ_INT("close reg node", mr_fs_close(&file), 0);
    }

    /* Clean up */
    FS_EXPECT_EQ_INT("unlink reg node", mr_fs_unlink("/rf-node/data"), 0);
    FS_EXPECT_EQ_INT("rmdir node dir", mr_fs_rmdir("/rf-node"), 0);
    FS_EXPECT_EQ_INT("umount rootfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    FS_EXPECT_EQ_INT("rootfs heap restored",
                     heap_after.used_bytes == heap_before.used_bytes, MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

MR_TEST(fs, rootfs_deep_umount_lifecycle) {
    mr_err_t ret;

    /* Mount RootFS and confirm the root is a directory */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }
    rootfs_stat_expect(__test_status, "/", 0, MR_INODE_DIR);

    /* Unmounting twice reports the missing mount once */
    FS_EXPECT_EQ_INT("umount rootfs", mr_fs_umount("/"), 0);
    FS_EXPECT_EQ_INT("umount unmounted", mr_fs_umount("/"), -MR_ENOENT);

    /* A fresh RootFS mounts cleanly over the bare root again */
    ret = fs_test_mount_root("rootfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("remount rootfs", ret, 0);
    if (ret != 0) {
        return;
    }
    FS_EXPECT_EQ_INT("mkdir after remount", mr_fs_mkdir("/rf-again"), 0);
    rootfs_stat_expect(__test_status, "/rf-again", 0, MR_INODE_DIR);
    FS_EXPECT_EQ_INT("rmdir after remount", mr_fs_rmdir("/rf-again"), 0);
    FS_EXPECT_EQ_INT("umount remounted rootfs", mr_fs_umount("/"), 0);
    return;
}

#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) &&                        \
          defined(MR_USE_FS_ROOTFS) */
