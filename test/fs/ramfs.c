/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_FS) && defined(MR_USE_FS_RAMFS)
#include <mrX.h>
#include "expect.h"
#include <mrX/test/fs/fs_test.h>

#if defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)
#define RAMFS_FIFO_CAP_DEFAULT (32)
#endif /* defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)   \
        */
#define RAMFS_RECLAIM_CYCLES (8)

#if defined(MR_USE_MALLOC)
static void ramfs_heap_expect(volatile mr_uint32_t *__test_status,
                              const mr_heap_info_t *before,
                              const mr_heap_info_t *after) {
    FS_EXPECT_EQ_INT("ramfs heap restored",
                     after->used_bytes == before->used_bytes, MR_TRUE);
    FS_EXPECT_EQ_INT("ramfs heap total kept",
                     after->total_bytes == before->total_bytes, MR_TRUE);
}
#endif /* defined(MR_USE_MALLOC) */
MR_TEST(fs, ramfs_regular_edges) {
    mr_ssize_t io_ret;
    char buffer[32];
    mr_file_t file;
    mr_stat_t stat;
    mr_err_t ret;

    /* Check RamFS regular edges */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a regular file */
    ret = mr_fs_open(&file, "/reg", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create reg file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Zero-length operations succeed without side effects */
    FS_EXPECT_EQ_INT("write zero", mr_fs_write(&file, "x", 0), 0);
    FS_EXPECT_EQ_INT("read zero", mr_fs_read(&file, buffer, 0), 0);
    FS_EXPECT_EQ_INT("read at eof", mr_fs_read(&file, buffer, 4), 0);

    /* Append at the end updates size and content */
    FS_EXPECT_EQ_INT("seek end", mr_fs_lseek(&file, 0, MR_SEEK_END), 0);
    FS_EXPECT_EQ_INT("append write", mr_fs_write(&file, "hello", 5), 5);
    FS_EXPECT_EQ_INT("stat append", mr_fs_fstat(&file, &stat), 0);
    FS_EXPECT_EQ_INT("append size", stat.size, 5);

    /* Partial read stops at end of file */
    FS_EXPECT_EQ_INT("seek mid", mr_fs_lseek(&file, 3, MR_SEEK_SET), 3);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("partial read", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "lo", 2), 0);
    }
    FS_EXPECT_EQ_INT("position after partial read",
                     mr_fs_lseek(&file, 0, MR_SEEK_CUR), 5);

    /* Writing past the signed position range is rejected */
    FS_EXPECT_EQ_INT("seek max", mr_fs_lseek(&file, MR_INT64_MAX, MR_SEEK_SET),
                     MR_INT64_MAX);
    FS_EXPECT_EQ_INT("write overflow pos", mr_fs_write(&file, "AB", 2),
                     -MR_ERANGE);

    /* Unlink while open keeps the handle usable until close */
    FS_EXPECT_EQ_INT("unlink open reg file", mr_fs_unlink("/reg"), 0);
    FS_EXPECT_EQ_INT("read after unlink", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                     0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read after unlink data", io_ret, 5);
    if (io_ret == 5) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "hello", 5), 0);
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close reg file", mr_fs_close(&file), 0);
    FS_EXPECT_EQ_INT("stat unlinked reg file", fs_test_stat("/reg", &stat),
                     -MR_ENOENT);
_exit:
    /* Unmount and verify all allocations were released */
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

#if defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)
MR_TEST(fs, ramfs_fifo_ring) {
    mr_ssize_t n;
    static const char full[] = "FGHIJKLMNOPQRSTVWXYZ123456789abc";
#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    mr_file_t file;
    char buffer[40];
    mr_ssize_t io_ret;
    mr_err_t ret;

    /* Init test state */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a FIFO with the default capacity */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/fifo"), 0);
    ret = mr_fs_open(&file, "/fifo", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("fifo seek rejected", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                     -MR_ESPIPE);

    /* Fill, drain partially, refill and wrap around the ring */
    FS_EXPECT_EQ_INT("fifo fill first",
                     mr_fs_write(&file, "ABCDEFGHIJKLMNOPQRST", 20), 20);
    FS_EXPECT_EQ_INT("fifo drain head", mr_fs_read(&file, buffer, 5), 5);
    FS_EXPECT_EQ_INT("fifo refill", mr_fs_write(&file, "VWXYZ12345", 10), 10);
    FS_EXPECT_EQ_INT("fifo write clamped to space",
                     mr_fs_write(&file, "6789abcdef", 10), 7);
    FS_EXPECT_EQ_INT("fifo write when full", mr_fs_write(&file, "x", 1), 0);

    /* Drain everything and verify the logical order survived the wrap */
    io_ret = 0;
    while (1) {
        n = mr_fs_read(&file, buffer + io_ret,
                       sizeof(buffer) - (mr_size_t)io_ret);
        if (n <= 0) {
            break;
        }
        io_ret += n;
    }
    FS_EXPECT_EQ_INT("fifo drained length", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret != RAMFS_FIFO_CAP_DEFAULT) {
        goto _close;
    }
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, full, RAMFS_FIFO_CAP_DEFAULT), 0);

    /* Empty FIFO reads return zero */
    FS_EXPECT_EQ_INT("fifo read empty",
                     mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Zero-length operations never touch the queue state */
    FS_EXPECT_EQ_INT("fifo write zero", mr_fs_write(&file, "x", 0), 0);
    FS_EXPECT_EQ_INT("fifo read zero", mr_fs_read(&file, buffer, 0), 0);

_close:
    /* Close file */
    FS_EXPECT_EQ_INT("close fifo", mr_fs_close(&file), 0);
_exit:
    /* FIFO nodes unlink like any other node */
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/fifo"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    ramfs_heap_expect(__test_status, &heap_before, &heap_after);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

#endif /* defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)   \
        */

MR_TEST(fs, ramfs_reclaim_cycles) {
#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    mr_file_t file;
    mr_stat_t stat;
    char path[24];
    int i;
    mr_err_t ret;
    mr_bool_t mounted;

    /* Init test state */
    file = (mr_file_t)MR_FILE_INIT(file);
    mounted = MR_FALSE;

    /* Mount RamFS with a heap snapshot before the test-owned allocations */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount reclaim ramfs", ret, 0);
    if (ret != 0) {
        return;
    }
    mounted = MR_TRUE;

    /* Grow, shrink, free, and unlink a fresh regular file on every cycle */
    for (i = 0; i < RAMFS_RECLAIM_CYCLES; i++) {
        mr_snprintf(path, sizeof(path), "/reclaim-%d", i);
        ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
        FS_EXPECT_EQ_INT("create reclaim file", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        FS_EXPECT_EQ_INT("write reclaim prefix",
                         mr_fs_write(&file, "prefix", 6), 6);
        FS_EXPECT_EQ_INT("seek reclaim hole",
                         mr_fs_lseek(&file, 64, MR_SEEK_SET), 64);
        FS_EXPECT_EQ_INT("write reclaim tail", mr_fs_write(&file, "tail", 4),
                         4);
        FS_EXPECT_EQ_INT("truncate reclaim middle", mr_fs_ftruncate(&file, 3),
                         0);
        FS_EXPECT_EQ_INT("truncate reclaim empty", mr_fs_ftruncate(&file, 0),
                         0);
        FS_EXPECT_EQ_INT("close reclaim file", mr_fs_close(&file), 0);
        FS_EXPECT_EQ_INT("unlink reclaim file", mr_fs_unlink(path), 0);
        FS_EXPECT_EQ_INT("reclaim path absent", fs_test_stat(path, &stat),
                         -MR_ENOENT);
    }
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close reclaim cleanup", mr_fs_close(&file), 0);
    }
    if (mounted) {
        FS_EXPECT_EQ_INT("umount reclaim ramfs", mr_fs_umount("/"), 0);
    }
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    ramfs_heap_expect(__test_status, &heap_before, &heap_after);
#endif /* defined(MR_USE_MALLOC) */
}

static void ramfs_mem_expect(volatile mr_uint32_t *__test_status,
                             const char *name, const void *actual,
                             const void *expected, mr_size_t size) {
    FS_EXPECT_EQ_INT(name, mr_memcmp(actual, expected, size), 0);
}

#if defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)
/* Create/destroy cycles for the FIFO reclaim test */
#define DEEP_FIFO_CYCLES (8)

/* FIFO test patterns */
static const char deep_fifo_data24[] = "0123456789abcdefghijklmn";
static const char deep_fifo_data16[] = "QRSTUVWXYZabcdef";
static const char deep_fifo_data32[] = "abcdefghijklmnopqrstuvwxyz012345";

MR_TEST(fs, ramfs_deep_fifo_exact_capacity) {
    static const char fill_a[] = "0123456789abcdefghijklmnopqrstuv";
    static const char fill_b[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";
    static const char fill_c[] = "zyxwvutsrqponmlkjihgfedcba543210";
    mr_ssize_t io_ret;
    char buffer[40];
    mr_file_t file;
    mr_err_t ret;

    /* Check RamFS fifo exact capacity */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a FIFO and fill it to the exact capacity in one write */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/df-cap"), 0);
    ret = mr_fs_open(&file, "/df-cap", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_write(&file, fill_a, RAMFS_FIFO_CAP_DEFAULT);
    FS_EXPECT_EQ_INT("exact capacity write", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("exact capacity read", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "exact capacity content", buffer,
                         fill_a, RAMFS_FIFO_CAP_DEFAULT);
    }
    FS_EXPECT_EQ_INT("read empty after drain",
                     mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Refill from the wrapped cursor position in one write */
    io_ret = mr_fs_write(&file, fill_b, RAMFS_FIFO_CAP_DEFAULT);
    FS_EXPECT_EQ_INT("wrapped exact write", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    io_ret = mr_fs_read(&file, buffer, RAMFS_FIFO_CAP_DEFAULT / 2);
    FS_EXPECT_EQ_INT("wrapped first half", io_ret, RAMFS_FIFO_CAP_DEFAULT / 2);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT / 2) {
        ramfs_mem_expect(__test_status, "wrapped first half content", buffer,
                         fill_b, RAMFS_FIFO_CAP_DEFAULT / 2);
    }
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("wrapped second half", io_ret, RAMFS_FIFO_CAP_DEFAULT / 2);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT / 2) {
        ramfs_mem_expect(__test_status, "wrapped second half content", buffer,
                         fill_b + RAMFS_FIFO_CAP_DEFAULT / 2,
                         RAMFS_FIFO_CAP_DEFAULT / 2);
    }

    /* A full FIFO rejects further data until it is drained again */
    io_ret = mr_fs_write(&file, fill_c, RAMFS_FIFO_CAP_DEFAULT);
    FS_EXPECT_EQ_INT("third exact write", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    FS_EXPECT_EQ_INT("write when full", mr_fs_write(&file, "x", 1), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("third drain", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "third drain content", buffer, fill_c,
                         RAMFS_FIFO_CAP_DEFAULT);
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close fifo", mr_fs_close(&file), 0);
_exit:
    /* Unlink file */
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/df-cap"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_fifo_wrap_edge) {
    char expected[RAMFS_FIFO_CAP_DEFAULT];
    mr_ssize_t io_ret;
    char buffer[40];
    mr_file_t file;
    mr_err_t ret;

    /* Check RamFS fifo wrap edge */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Park both cursors at a non-zero offset with an empty FIFO */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/df-wrap"), 0);
    ret = mr_fs_open(&file, "/df-wrap", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT(
        "fill to boundary",
        mr_fs_write(&file, deep_fifo_data24, sizeof(deep_fifo_data24) - 1),
        sizeof(deep_fifo_data24) - 1);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("drain to boundary", io_ret, sizeof(deep_fifo_data24) - 1);
    if (io_ret == (mr_ssize_t)(sizeof(deep_fifo_data24) - 1)) {
        ramfs_mem_expect(__test_status, "boundary content", buffer,
                         deep_fifo_data24, sizeof(deep_fifo_data24) - 1);
    }

    /* An empty FIFO with the cursor at 24 still accepts a full write */
    FS_EXPECT_EQ_INT(
        "split write",
        mr_fs_write(&file, deep_fifo_data16, sizeof(deep_fifo_data16) - 1),
        sizeof(deep_fifo_data16) - 1);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("split read", io_ret, sizeof(deep_fifo_data16) - 1);
    if (io_ret == (mr_ssize_t)(sizeof(deep_fifo_data16) - 1)) {
        ramfs_mem_expect(__test_status, "split read content", buffer,
                         deep_fifo_data16, sizeof(deep_fifo_data16) - 1);
    }

    /* Fill completely, then rotate one byte through the full ring */
    FS_EXPECT_EQ_INT(
        "fill complete",
        mr_fs_write(&file, deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT),
        RAMFS_FIFO_CAP_DEFAULT);
    FS_EXPECT_EQ_INT("write when full", mr_fs_write(&file, "x", 1), 0);
    io_ret = mr_fs_read(&file, buffer, 1);
    FS_EXPECT_EQ_INT("rotate read", io_ret, 1);
    if (io_ret == 1) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], deep_fifo_data32[0]);
    }
    FS_EXPECT_EQ_INT("rotate write", mr_fs_write(&file, "Z", 1), 1);

    /* The rotated ring drains in order through a single wrapped read */
    mr_memcpy(expected, deep_fifo_data32 + 1, RAMFS_FIFO_CAP_DEFAULT - 1);
    expected[RAMFS_FIFO_CAP_DEFAULT - 1] = 'Z';
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("rotated drain", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "rotated drain content", buffer,
                         expected, RAMFS_FIFO_CAP_DEFAULT);
    }
    FS_EXPECT_EQ_INT("rotated empty", mr_fs_read(&file, buffer, sizeof(buffer)),
                     0);

    /* Close file */
    FS_EXPECT_EQ_INT("close fifo", mr_fs_close(&file), 0);
_exit:
    /* Unlink file */
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/df-wrap"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_fifo_two_readers) {
    mr_file_t reader1;
    mr_file_t reader2;
    mr_ssize_t io_ret;
    mr_file_t writer;
    char buffer[8];
    mr_err_t ret;

    /* Check RamFS fifo two readers */
    writer = (mr_file_t)MR_FILE_INIT(writer);
    reader1 = (mr_file_t)MR_FILE_INIT(reader1);
    reader2 = (mr_file_t)MR_FILE_INIT(reader2);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* One writer and two readers share a single queue */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/df-rd"), 0);
    ret = mr_fs_open(&writer, "/df-rd", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writer", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader1, "/df-rd", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open reader1", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader2, "/df-rd", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open reader2", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Interleaved reads consume disjoint byte ranges */
    FS_EXPECT_EQ_INT("write five", mr_fs_write(&writer, "ABCDE", 5), 5);
    io_ret = mr_fs_read(&reader1, buffer, 2);
    FS_EXPECT_EQ_INT("reader1 partial", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "AB", 2), 0);
    }
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("reader2 rest", io_ret, 3);
    if (io_ret == 3) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "CDE", 3), 0);
    }
    FS_EXPECT_EQ_INT("reader1 empty",
                     mr_fs_read(&reader1, buffer, sizeof(buffer)), 0);

    /* Access mode violations are reported per handle */
    FS_EXPECT_EQ_INT("write on reader", mr_fs_write(&reader1, "x", 1),
                     -MR_EBADF);
    FS_EXPECT_EQ_INT("read on writer",
                     mr_fs_read(&writer, buffer, sizeof(buffer)), -MR_EBADF);

    /* Closing one reader keeps the remaining pair working */
    FS_EXPECT_EQ_INT("close reader1", mr_fs_close(&reader1), 0);
    FS_EXPECT_EQ_INT("write two", mr_fs_write(&writer, "FG", 2), 2);
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("reader2 after close", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "FG", 2), 0);
    }
    FS_EXPECT_EQ_INT("write three", mr_fs_write(&writer, "HIJ", 3), 3);
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("reader2 final", io_ret, 3);
    if (io_ret == 3) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "HIJ", 3), 0);
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close reader2", mr_fs_close(&reader2), 0);
    FS_EXPECT_EQ_INT("close writer", mr_fs_close(&writer), 0);
_exit:
    if (writer.inode) {
        FS_EXPECT_EQ_INT("close writer cleanup", mr_fs_close(&writer), 0);
    }
    if (reader1.inode) {
        FS_EXPECT_EQ_INT("close reader1 cleanup", mr_fs_close(&reader1), 0);
    }
    if (reader2.inode) {
        FS_EXPECT_EQ_INT("close reader2 cleanup", mr_fs_close(&reader2), 0);
    }
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/df-rd"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_fifo_two_writers) {
    mr_file_t writer1;
    mr_file_t writer2;
    mr_ssize_t io_ret;
    mr_file_t reader;
    char buffer[8];
    mr_err_t ret;

    /* Check RamFS fifo two writers */
    writer1 = (mr_file_t)MR_FILE_INIT(writer1);
    writer2 = (mr_file_t)MR_FILE_INIT(writer2);
    reader = (mr_file_t)MR_FILE_INIT(reader);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Two writers alternate on one queue with a single consumer */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/df-wr"), 0);
    ret = mr_fs_open(&writer1, "/df-wr", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writer1", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&writer2, "/df-wr", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writer2", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader, "/df-wr", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open reader", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Interleaved writes preserve the call order in the byte stream */
    FS_EXPECT_EQ_INT("writer1 three", mr_fs_write(&writer1, "123", 3), 3);
    FS_EXPECT_EQ_INT("writer2 two", mr_fs_write(&writer2, "45", 2), 2);
    FS_EXPECT_EQ_INT("writer1 one", mr_fs_write(&writer1, "6", 1), 1);
    io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("drain interleave", io_ret, 6);
    if (io_ret == 6) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "123456", 6), 0);
    }

    /* Queued data outlives every handle being closed */
    FS_EXPECT_EQ_INT("writer2 tail", mr_fs_write(&writer2, "789", 3), 3);
    FS_EXPECT_EQ_INT("close writer1", mr_fs_close(&writer1), 0);
    FS_EXPECT_EQ_INT("close writer2", mr_fs_close(&writer2), 0);
    FS_EXPECT_EQ_INT("close reader", mr_fs_close(&reader), 0);
    ret = mr_fs_open(&reader, "/df-wr", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("reopen reader", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read after reopen", io_ret, 3);
    if (io_ret == 3) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "789", 3), 0);
    }
    FS_EXPECT_EQ_INT("close reopened reader", mr_fs_close(&reader), 0);
_exit:
    /* Close file */
    if (writer1.inode) {
        FS_EXPECT_EQ_INT("close writer1 cleanup", mr_fs_close(&writer1), 0);
    }
    if (writer2.inode) {
        FS_EXPECT_EQ_INT("close writer2 cleanup", mr_fs_close(&writer2), 0);
    }
    if (reader.inode) {
        FS_EXPECT_EQ_INT("close reader cleanup", mr_fs_close(&reader), 0);
    }
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/df-wr"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_fifo_flags_stat) {
    mr_ssize_t io_ret;
    mr_file_t file;
    mr_stat_t stat;
    char buffer[8];
    mr_err_t ret;

    /* Check RamFS fifo flags stat */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Queue some data and reopen with O_TRUNC */
    FS_EXPECT_EQ_INT("mkfifo", mr_fs_mkfifo("/df-fl"), 0);
    ret = mr_fs_open(&file, "/df-fl", MR_O_WRONLY);
    FS_EXPECT_EQ_INT("open writer", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("seed fifo", mr_fs_write(&file, "XY", 2), 2);
    FS_EXPECT_EQ_INT("close writer", mr_fs_close(&file), 0);

    /* O_TRUNC only applies to regular files and keeps FIFO data */
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDWR | MR_O_TRUNC);
    FS_EXPECT_EQ_INT("open trunc fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("trunc keeps data", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "XY", 2), 0);
    }

    /* Every seek base is rejected on a FIFO */
    FS_EXPECT_EQ_INT("seek set fifo", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                     -MR_ESPIPE);
    FS_EXPECT_EQ_INT("seek cur fifo", mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                     -MR_ESPIPE);
    FS_EXPECT_EQ_INT("seek end fifo", mr_fs_lseek(&file, 0, MR_SEEK_END),
                     -MR_ESPIPE);

    /* The status reports a zero-length FIFO inode */
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("fstat fifo", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("fifo stat type", stat.type, MR_INODE_FIFO);
        FS_EXPECT_EQ_INT("fifo stat size", stat.size, 0);
    }

    /* Writes through the trunc-mode handle still work */
    FS_EXPECT_EQ_INT("write trunc fifo", mr_fs_write(&file, "Z", 1), 1);
    FS_EXPECT_EQ_INT("close trunc fifo", mr_fs_close(&file), 0);

    /* O_APPEND writes land on the queue like any other write */
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read queued", io_ret, 1);
        if (io_ret == 1) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'Z');
        }
        FS_EXPECT_EQ_INT("close reader", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/df-fl", MR_O_WRONLY | MR_O_APPEND);
    FS_EXPECT_EQ_INT("open append fifo", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("append fifo write", mr_fs_write(&file, "W", 1), 1);
        FS_EXPECT_EQ_INT("close append fifo", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open final reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read appended", io_ret, 1);
        if (io_ret == 1) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'W');
        }
        FS_EXPECT_EQ_INT("close final reader", mr_fs_close(&file), 0);
    }
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close fifo cleanup", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("unlink fifo", mr_fs_unlink("/df-fl"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_fifo_reclaim_cycles) {
#if defined(MR_USE_MALLOC)
    mr_heap_info_t heap_before;
    mr_heap_info_t heap_after;
#endif /* defined(MR_USE_MALLOC) */
    mr_file_t writer;
    mr_file_t reader;
    char buffer[RAMFS_FIFO_CAP_DEFAULT];
    int i;
    mr_err_t ret;
    mr_ssize_t io_ret;

    /* Init test state */
    writer = (mr_file_t)MR_FILE_INIT(writer);
    reader = (mr_file_t)MR_FILE_INIT(reader);

    /* Snapshot the heap before the test owns any allocation */
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_before = mr_heap_information(MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Cycle a FIFO through create, dual open, full transfer and removal */
    for (i = 0; i < DEEP_FIFO_CYCLES; i++) {
        FS_EXPECT_EQ_INT("mkfifo cycle", mr_fs_mkfifo("/df-cycle"), 0);
        ret = mr_fs_open(&writer, "/df-cycle", MR_O_WRONLY);
        FS_EXPECT_EQ_INT("open cycle writer", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        ret = mr_fs_open(&reader, "/df-cycle", MR_O_RDONLY);
        FS_EXPECT_EQ_INT("open cycle reader", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        FS_EXPECT_EQ_INT(
            "write cycle",
            mr_fs_write(&writer, deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT),
            RAMFS_FIFO_CAP_DEFAULT);
        io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("read cycle", io_ret, RAMFS_FIFO_CAP_DEFAULT);
        if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
            ramfs_mem_expect(__test_status, "read cycle content", buffer,
                             deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT);
        }
        FS_EXPECT_EQ_INT("close cycle writer", mr_fs_close(&writer), 0);
        FS_EXPECT_EQ_INT("close cycle reader", mr_fs_close(&reader), 0);
        FS_EXPECT_EQ_INT("unlink cycle", mr_fs_unlink("/df-cycle"), 0);
    }
_exit:
    /* Close file */
    if (writer.inode) {
        FS_EXPECT_EQ_INT("close writer cleanup", mr_fs_close(&writer), 0);
    }
    if (reader.inode) {
        FS_EXPECT_EQ_INT("close reader cleanup", mr_fs_close(&reader), 0);
    }
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    FS_EXPECT_EQ_INT("fifo heap restored",
                     heap_after.used_bytes == heap_before.used_bytes, MR_TRUE);
    FS_EXPECT_EQ_INT("fifo heap total kept",
                     heap_after.total_bytes == heap_before.total_bytes,
                     MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

#endif /* defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)   \
        */

/* Sparse write offset exercising a large zero-filled hole */
#define DEEP_HOLE_OFFSET (100000)

MR_TEST(fs, ramfs_deep_regular_large_hole) {
    mr_uint8_t zeros[64];
    mr_uint8_t chunk[64];
    mr_uint8_t last[64];
    mr_size_t last_len;
    mr_ssize_t io_ret;
    mr_int64_t total;
    char buffer[16];
    mr_file_t file;
    mr_stat_t stat;
    mr_err_t ret;

    /* Check RamFS regular large hole */
    file = (mr_file_t)MR_FILE_INIT(file);
    last_len = 0;
    total = 0;

    /* Mount RamFS */
    mr_memset(zeros, 0, sizeof(zeros));
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Write four bytes at a large offset on a fresh file */
    ret = mr_fs_open(&file, "/df-hole", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create hole file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("seek hole",
                     mr_fs_lseek(&file, DEEP_HOLE_OFFSET, MR_SEEK_SET),
                     DEEP_HOLE_OFFSET);
    FS_EXPECT_EQ_INT("write tail", mr_fs_write(&file, "TAIL", 4), 4);
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat hole file", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("hole size", stat.size, DEEP_HOLE_OFFSET + 4);
    }

    /* Streaming the whole file back yields zeros and the tail only */
    FS_EXPECT_EQ_INT("seek head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    while ((io_ret = mr_fs_read(&file, chunk, sizeof(chunk))) > 0) {
        if (total == 0) {
            ramfs_mem_expect(__test_status, "hole prefix zeros", chunk, zeros,
                             sizeof(chunk));
        }
        mr_memcpy(last, chunk, (mr_size_t)io_ret);
        last_len = (mr_size_t)io_ret;
        total += io_ret;
    }
    FS_EXPECT_EQ_INT("hole stream total", total, DEEP_HOLE_OFFSET + 4);
    if (total == DEEP_HOLE_OFFSET + 4) {
        FS_EXPECT_EQ_INT("hole tail chunk", (mr_int64_t)last_len,
                         (DEEP_HOLE_OFFSET + 4) % 64);
        if (last_len == 36U) {
            ramfs_mem_expect(__test_status, "hole tail content", last + 32,
                             "TAIL", 4);
        }
    }

    /* Reads at and beyond end of file return zero without moving data */
    FS_EXPECT_EQ_INT("read at eof", mr_fs_read(&file, buffer, sizeof(buffer)),
                     0);
    FS_EXPECT_EQ_INT("seek past eof",
                     mr_fs_lseek(&file, DEEP_HOLE_OFFSET + 14, MR_SEEK_SET),
                     DEEP_HOLE_OFFSET + 14);
    FS_EXPECT_EQ_INT("read past eof", mr_fs_read(&file, buffer, sizeof(buffer)),
                     0);

    /* Writing past the hole extends the file across the gap */
    FS_EXPECT_EQ_INT("write past eof", mr_fs_write(&file, "X", 1), 1);
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat extended", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("extended size", stat.size, DEEP_HOLE_OFFSET + 15);
    }
    FS_EXPECT_EQ_INT("seek gap",
                     mr_fs_lseek(&file, DEEP_HOLE_OFFSET + 4, MR_SEEK_SET),
                     DEEP_HOLE_OFFSET + 4);
    io_ret = mr_fs_read(&file, buffer, 10);
    FS_EXPECT_EQ_INT("read gap", io_ret, 10);
    if (io_ret == 10) {
        ramfs_mem_expect(__test_status, "gap zeros", buffer, zeros, 10);
    }
    io_ret = mr_fs_read(&file, buffer, 1);
    FS_EXPECT_EQ_INT("read gap tail", io_ret, 1);
    if (io_ret == 1) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], 'X');
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close hole file", mr_fs_close(&file), 0);
_exit:
    if (file.inode) {
        FS_EXPECT_EQ_INT("close hole cleanup", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("unlink hole file", mr_fs_unlink("/df-hole"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_regular_write_bounds) {
    mr_ssize_t io_ret;
    char buffer[16];
    mr_file_t file;
    mr_stat_t stat;
    mr_err_t ret;

    /* Check RamFS regular write bounds */
    file = (mr_file_t)MR_FILE_INIT(file);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Seed a small file */
    ret = mr_fs_open(&file, "/df-bnd", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create bounds file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("write seed", mr_fs_write(&file, "0123456789", 10), 10);

    /* A write crossing the signed position limit is rejected */
    FS_EXPECT_EQ_INT("seek max", mr_fs_lseek(&file, MR_INT64_MAX, MR_SEEK_SET),
                     MR_INT64_MAX);
    FS_EXPECT_EQ_INT("write at max", mr_fs_write(&file, "A", 1), -MR_ERANGE);

    /* A write ending exactly at the limit fails the allocation instead */
    FS_EXPECT_EQ_INT("seek below max",
                     mr_fs_lseek(&file, MR_INT64_MAX - 1, MR_SEEK_SET),
                     MR_INT64_MAX - 1);
    FS_EXPECT_EQ_INT("write to max", mr_fs_write(&file, "A", 1), -MR_ENOMEM);

    /* Failed writes leave size, content and position untouched */
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat after failed writes", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("size kept", stat.size, 10);
    }
    FS_EXPECT_EQ_INT("position kept", mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                     MR_INT64_MAX - 1);

    /* Truncating to the allocation limit fails without touching the file */
    FS_EXPECT_EQ_INT("truncate max", mr_fs_ftruncate(&file, MR_INT64_MAX),
                     -MR_ENOMEM);
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat after failed truncate", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("truncate size kept", stat.size, 10);
    }
    FS_EXPECT_EQ_INT("seek head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read kept", io_ret, 10);
    if (io_ret == 10) {
        ramfs_mem_expect(__test_status, "content kept", buffer, "0123456789",
                         10);
    }

    /* After freeing the buffer a fresh hole write rebuilds the file */
    FS_EXPECT_EQ_INT("truncate zero", mr_fs_ftruncate(&file, 0), 0);
    FS_EXPECT_EQ_INT("seek rebuild", mr_fs_lseek(&file, 50000, MR_SEEK_SET),
                     50000);
    FS_EXPECT_EQ_INT("write rebuild", mr_fs_write(&file, "R", 1), 1);
    ret = mr_fs_fstat(&file, &stat);
    FS_EXPECT_EQ_INT("stat rebuilt", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("rebuilt size", stat.size, 50001);
    }
    FS_EXPECT_EQ_INT("seek rebuilt head",
                     mr_fs_lseek(&file, 49999, MR_SEEK_SET), 49999);
    io_ret = mr_fs_read(&file, buffer, 2);
    FS_EXPECT_EQ_INT("read rebuilt", io_ret, 2);
    if (io_ret == 2) {
        FS_EXPECT_EQ_INT("rebuilt hole byte", buffer[0], 0);
        FS_EXPECT_EQ_INT("rebuilt data byte", buffer[1], 'R');
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close bounds file", mr_fs_close(&file), 0);
_exit:
    if (file.inode) {
        FS_EXPECT_EQ_INT("close bounds cleanup", mr_fs_close(&file), 0);
    }
    FS_EXPECT_EQ_INT("unlink bounds file", mr_fs_unlink("/df-bnd"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_regular_two_handles) {
    mr_uint8_t zeros[8];
    mr_ssize_t io_ret;
    mr_file_t second;
    mr_file_t first;
    char buffer[16];
    mr_stat_t stat;
    mr_err_t ret;

    /* Check RamFS regular two handles */
    first = (mr_file_t)MR_FILE_INIT(first);
    second = (mr_file_t)MR_FILE_INIT(second);

    /* Mount RamFS */
    mr_memset(zeros, 0, sizeof(zeros));
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* One writer handle and one later reader handle */
    ret = mr_fs_open(&first, "/df-two", MR_O_RDWR | MR_O_CREAT);
    FS_EXPECT_EQ_INT("create two file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("first write", mr_fs_write(&first, "abcdef", 6), 6);
    ret = mr_fs_open(&second, "/df-two", MR_O_RDWR);
    FS_EXPECT_EQ_INT("open second handle", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Each handle tracks its own position */
    io_ret = mr_fs_read(&second, buffer, 3);
    FS_EXPECT_EQ_INT("second read", io_ret, 3);
    if (io_ret == 3) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "abc", 3), 0);
    }
    FS_EXPECT_EQ_INT("first position kept", mr_fs_lseek(&first, 0, MR_SEEK_CUR),
                     6);

    /* New bytes written by the first are visible to the second */
    FS_EXPECT_EQ_INT("first extend", mr_fs_write(&first, "XY", 2), 2);
    io_ret = mr_fs_read(&second, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("second sees growth", io_ret, 5);
    if (io_ret == 5) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "defXY", 5), 0);
    }

    /* An external shrink strands the first handle at end of file */
    FS_EXPECT_EQ_INT("second shrink", mr_fs_ftruncate(&second, 2), 0);
    FS_EXPECT_EQ_INT("read stranded",
                     mr_fs_read(&first, buffer, sizeof(buffer)), 0);
    FS_EXPECT_EQ_INT("seek shrunk head", mr_fs_lseek(&first, 0, MR_SEEK_SET),
                     0);
    io_ret = mr_fs_read(&first, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read shrunk", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "ab", 2), 0);
    }

    /* A hole write after the shrink zero-fills only the new gap */
    FS_EXPECT_EQ_INT("seek hole two", mr_fs_lseek(&first, 10, MR_SEEK_SET), 10);
    FS_EXPECT_EQ_INT("write hole two", mr_fs_write(&first, "Q", 1), 1);
    ret = mr_fs_fstat(&second, &stat);
    FS_EXPECT_EQ_INT("stat hole two", ret, 0);
    if (ret == 0) {
        FS_EXPECT_EQ_INT("hole two size", stat.size, 11);
    }
    FS_EXPECT_EQ_INT("seek second head", mr_fs_lseek(&second, 0, MR_SEEK_SET),
                     0);
    io_ret = mr_fs_read(&second, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read hole two", io_ret, 11);
    if (io_ret == 11) {
        FS_EXPECT_EQ_INT("hole two head", buffer[0], 'a');
        FS_EXPECT_EQ_INT("hole two second", buffer[1], 'b');
        ramfs_mem_expect(__test_status, "hole two zeros", buffer + 2, zeros, 8);
        FS_EXPECT_EQ_INT("hole two tail", buffer[10], 'Q');
    }

    /* Close file */
    FS_EXPECT_EQ_INT("close first handle", mr_fs_close(&first), 0);
    FS_EXPECT_EQ_INT("close second handle", mr_fs_close(&second), 0);
_exit:
    if (first.inode) {
        FS_EXPECT_EQ_INT("close first cleanup", mr_fs_close(&first), 0);
    }
    if (second.inode) {
        FS_EXPECT_EQ_INT("close second cleanup", mr_fs_close(&second), 0);
    }
    FS_EXPECT_EQ_INT("unlink two file", mr_fs_unlink("/df-two"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_regular_append_edges) {
    static const char data[] = "123456789abcdef";
    mr_ssize_t io_ret;
    mr_file_t reader;
    mr_file_t file;
    char buffer[16];
    mr_size_t i;
    mr_err_t ret;

    /* Check RamFS regular append edges */
    file = (mr_file_t)MR_FILE_INIT(file);
    reader = (mr_file_t)MR_FILE_INIT(reader);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    FS_EXPECT_EQ_INT("mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* An append handle may also read from its own position */
    ret = mr_fs_open(&file, "/df-app", MR_O_RDWR | MR_O_CREAT | MR_O_APPEND);
    FS_EXPECT_EQ_INT("open append rdwr", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("append write one", mr_fs_write(&file, "12", 2), 2);
    FS_EXPECT_EQ_INT("append position after write",
                     mr_fs_lseek(&file, 0, MR_SEEK_CUR), 2);
    FS_EXPECT_EQ_INT("seek before append read",
                     mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("append handle read", io_ret, 2);
    if (io_ret == 2) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "12", 2), 0);
    }

    /* A zero-length append write keeps the current position untouched */
    FS_EXPECT_EQ_INT("seek append head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    FS_EXPECT_EQ_INT("append write zero", mr_fs_write(&file, "x", 0), 0);
    FS_EXPECT_EQ_INT("append position restored",
                     mr_fs_lseek(&file, 0, MR_SEEK_CUR), 0);

    /* A non-empty append write still selects end of file */
    FS_EXPECT_EQ_INT("append write two", mr_fs_write(&file, "3", 1), 1);
    FS_EXPECT_EQ_INT("append position end", mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                     3);

    /* Small appends keep the previous data and stop at the file size */
    for (i = 3; i < sizeof(data) - 1; i++) {
        FS_EXPECT_EQ_INT("append byte", mr_fs_write(&file, data + i, 1), 1);
    }
    FS_EXPECT_EQ_INT("seek append head", mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read appended bytes", io_ret, 15);
    if (io_ret == 15) {
        ramfs_mem_expect(__test_status, "appended bytes", buffer, data, 15);
    }

    /* Extending a truncated file must not expose the old tail */
    FS_EXPECT_EQ_INT("shrink file", mr_fs_ftruncate(&file, 10), 0);
    FS_EXPECT_EQ_INT("extend file", mr_fs_ftruncate(&file, 11), 0);
    FS_EXPECT_EQ_INT("extend again", mr_fs_ftruncate(&file, 14), 0);
    FS_EXPECT_EQ_INT("append tail", mr_fs_write(&file, "T", 1), 1);
    FS_EXPECT_EQ_INT("seek tail", mr_fs_lseek(&file, 9, MR_SEEK_SET), 9);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    FS_EXPECT_EQ_INT("read extended tail", io_ret, 6);
    if (io_ret == 6) {
        ramfs_mem_expect(__test_status, "extended tail", buffer, "a\0\0\0\0T",
                         6);
    }

    /* O_TRUNC combined with O_APPEND empties the file before appending */
    FS_EXPECT_EQ_INT("close append handle", mr_fs_close(&file), 0);
    ret = mr_fs_open(&file, "/df-app", MR_O_WRONLY | MR_O_APPEND | MR_O_TRUNC);
    FS_EXPECT_EQ_INT("open append trunc", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    FS_EXPECT_EQ_INT("append after trunc", mr_fs_write(&file, "T", 1), 1);
    FS_EXPECT_EQ_INT("append trunc position",
                     mr_fs_lseek(&file, 0, MR_SEEK_CUR), 1);
    FS_EXPECT_EQ_INT("close append trunc", mr_fs_close(&file), 0);

    /* The truncated file holds only the appended byte */
    ret = mr_fs_open(&reader, "/df-app", MR_O_RDONLY);
    FS_EXPECT_EQ_INT("open verify reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
        FS_EXPECT_EQ_INT("verify content", io_ret, 1);
        if (io_ret == 1) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'T');
        }
        FS_EXPECT_EQ_INT("close verify reader", mr_fs_close(&reader), 0);
    }
_exit:
    /* Close file */
    if (file.inode) {
        FS_EXPECT_EQ_INT("close file cleanup", mr_fs_close(&file), 0);
    }
    if (reader.inode) {
        FS_EXPECT_EQ_INT("close reader cleanup", mr_fs_close(&reader), 0);
    }
    FS_EXPECT_EQ_INT("unlink app file", mr_fs_unlink("/df-app"), 0);
    FS_EXPECT_EQ_INT("umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs_matrix, seek_and_zero_io) {
    static const struct {
        mr_int64_t offset;
        int whence;
        mr_int64_t result;
        mr_int64_t position;
    } cases[] = {
        {           3, MR_SEEK_SET,          3, 3},
        {           2, MR_SEEK_CUR,          5, 5},
        {          -1, MR_SEEK_END,          2, 2},
        {          -1, MR_SEEK_SET, -MR_EINVAL, 2},
        {          -3, MR_SEEK_CUR, -MR_EINVAL, 2},
        {          -4, MR_SEEK_END, -MR_EINVAL, 2},
        {           0,          99, -MR_EINVAL, 2},
        {MR_INT64_MAX, MR_SEEK_CUR, -MR_ERANGE, 2},
        {MR_INT64_MAX, MR_SEEK_END, -MR_ERANGE, 2},
    };
    mr_file_t file = MR_FILE_INIT(file);
    mr_stat_t stat;
    char byte = 'X';
    mr_size_t i;
    mr_err_t ret;

    MR_TEST_ASSERT_EQ_INT(fs_test_mount_root("ramfs", 0, MR_NULL), 0);
    ret = mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(mr_fs_write(&file, "abc", 3), 3);
        for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
            MR_TEST_EXPECT_EQ_INT(
                mr_fs_lseek(&file, cases[i].offset, cases[i].whence),
                cases[i].result);
            MR_TEST_EXPECT_EQ_INT(mr_fs_lseek(&file, 0, MR_SEEK_CUR),
                                  cases[i].position);
        }
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 0), 0);
        MR_TEST_EXPECT_EQ_INT(byte, 'X');
        MR_TEST_EXPECT_EQ_INT(mr_fs_write(&file, "x", 0), 0);
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 1), 1);
        MR_TEST_EXPECT_EQ_INT(byte, 'c');
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 1), 0);
        ret = mr_fs_fstat(&file, &stat);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret == 0) {
            MR_TEST_EXPECT_EQ_INT(stat.size, 3);
        }
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_fs_umount("/"), 0);
}

MR_TEST(fs_matrix, namespace_errors) {
    mr_file_t file = MR_FILE_INIT(file);
    mr_stat_t stat;

    MR_TEST_ASSERT_EQ_INT(fs_test_mount_root("ramfs", 0, MR_NULL), 0);
    MR_TEST_EXPECT_EQ_INT(mr_fs_rmdir("/missing"), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(
        mr_fs_open(&file, "/missing/new", MR_O_RDWR | MR_O_CREAT), -MR_ENOENT);
    if (file.inode) {
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }
    MR_TEST_EXPECT_EQ_INT(fs_test_stat("/missing", &stat), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_fs_mknod("/bad", MR_INODE_NONE, MR_NULL),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(fs_test_stat("/bad", &stat), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_fs_umount("/"), 0);
}

MR_TEST(fs_matrix, rename_and_readdir) {
    mr_file_t file = MR_FILE_INIT(file);
    mr_dirent_t entry;
    mr_stat_t stat;
    mr_err_t ret;

    MR_TEST_ASSERT_EQ_INT(fs_test_mount_root("ramfs", 0, MR_NULL), 0);
    MR_TEST_EXPECT_EQ_INT(mr_fs_mkdir("/top"), 0);
    MR_TEST_EXPECT_EQ_INT(mr_fs_mkdir("/top/dir"), 0);
    ret = mr_fs_open(&file, "/top/dir", MR_O_RDONLY);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(mr_fs_readdir(&file, &entry), 0);
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }

    ret = mr_fs_open(&file, "/top/dir/old", MR_O_RDWR | MR_O_CREAT);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(mr_fs_write(&file, "x", 1), 1);
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_fs_rmdir("/top/dir/old"), -MR_ENOTDIR);
    MR_TEST_EXPECT_EQ_INT(mr_fs_rename("/top/dir/old", "/top/dir/item"), 0);
    MR_TEST_EXPECT_EQ_INT(fs_test_stat("/top/dir/old", &stat), -MR_ENOENT);
    MR_TEST_EXPECT_EQ_INT(mr_fs_rename("/top/dir", "/new"), 0);
    MR_TEST_EXPECT_EQ_INT(fs_test_stat("/top/dir", &stat), -MR_ENOENT);
    ret = fs_test_stat("/new/item", &stat);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(stat.size, 1);
    }
    ret = mr_fs_open(&file, "/new", MR_O_RDONLY);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        ret = mr_fs_readdir(&file, &entry);
        MR_TEST_EXPECT_EQ_INT(ret, 1);
        if (ret == 1) {
            MR_TEST_EXPECT_EQ_INT(mr_strcmp(entry.name, "item"), 0);
            MR_TEST_EXPECT_EQ_INT(entry.type, MR_INODE_REG);
        }
        MR_TEST_EXPECT_EQ_INT(mr_fs_readdir(&file, &entry), 0);
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_fs_umount("/"), 0);
}

MR_TEST(fs_matrix, fifo_roundtrip) {
    mr_stat_t stat;

    MR_TEST_ASSERT_EQ_INT(fs_test_mount_root("ramfs", 0, MR_NULL), 0);
#if defined(MR_USE_FS_RAMFS_FIFO)
    mr_file_t file = MR_FILE_INIT(file);
    char byte = 'X';
    mr_err_t ret;

    MR_TEST_EXPECT_EQ_INT(mr_fs_mkfifo("/fifo"), 0);
    ret = fs_test_stat("/fifo", &stat);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(stat.type, MR_INODE_FIFO);
    }
    ret = mr_fs_open(&file, "/fifo", MR_O_RDWR);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 1), 0);
        MR_TEST_EXPECT_EQ_INT(mr_fs_write(&file, "x", 1), 1);
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 1), 1);
        MR_TEST_EXPECT_EQ_INT(byte, 'x');
        MR_TEST_EXPECT_EQ_INT(mr_fs_read(&file, &byte, 1), 0);
        MR_TEST_EXPECT_EQ_INT(mr_fs_close(&file), 0);
    }
#else
    MR_TEST_EXPECT_EQ_INT(mr_fs_mkfifo("/fifo"), -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_INT(fs_test_stat("/fifo", &stat), -MR_ENOENT);
#endif /* defined(MR_USE_FS_RAMFS_FIFO) */
    MR_TEST_EXPECT_EQ_INT(mr_fs_umount("/"), 0);
}

#endif /* MR_USE_TEST && MR_USE_FS && MR_USE_FS_RAMFS */
