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
#include <mrX/test/fs/fs_test.h>

#if defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)
#define RAMFS_FIFO_CAP_DEFAULT          (32)
#endif /* defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)   \
        */
#define RAMFS_RECLAIM_CYCLES            (8)

static void ramfs_expect(volatile mr_uint32_t *__test_status, const char *name,
                         mr_int64_t actual, mr_int64_t expected) {
    MR_IGNORE(name);

    MR_TEST_EXPECT_EQ_INT(actual, expected);
}

#if defined(MR_USE_MALLOC)
static void ramfs_heap_expect(volatile mr_uint32_t *__test_status,
                              const mr_heap_info_t *before,
                              const mr_heap_info_t *after) {
    ramfs_expect(__test_status, "ramfs heap restored",
                 after->used_bytes == before->used_bytes, MR_TRUE);
    ramfs_expect(__test_status, "ramfs heap total kept",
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a regular file */
    ret = mr_fs_open(&file, "/reg", MR_O_RDWR | MR_O_CREAT);
    ramfs_expect(__test_status, "create reg file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Zero-length operations succeed without side effects */
    ramfs_expect(__test_status, "write zero", mr_fs_write(&file, "x", 0), 0);
    ramfs_expect(__test_status, "read zero", mr_fs_read(&file, buffer, 0), 0);
    ramfs_expect(__test_status, "read at eof", mr_fs_read(&file, buffer, 4), 0);

    /* Append at the end updates size and content */
    ramfs_expect(__test_status, "seek end", mr_fs_lseek(&file, 0, MR_SEEK_END),
                 0);
    ramfs_expect(__test_status, "append write", mr_fs_write(&file, "hello", 5),
                 5);
    ramfs_expect(__test_status, "stat append", mr_fs_fstat(&file, &stat), 0);
    ramfs_expect(__test_status, "append size", stat.size, 5);

    /* Partial read stops at end of file */
    ramfs_expect(__test_status, "seek mid", mr_fs_lseek(&file, 3, MR_SEEK_SET),
                 3);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "partial read", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "lo", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "lo", 2), 0);
    }
    ramfs_expect(__test_status, "position after partial read",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), 5);

    /* Writing past the signed position range is rejected */
    ramfs_expect(__test_status, "seek max",
                 mr_fs_lseek(&file, MR_INT64_MAX, MR_SEEK_SET), MR_INT64_MAX);
    ramfs_expect(__test_status, "write overflow pos",
                 mr_fs_write(&file, "AB", 2), -MR_ERANGE);

    /* Unlink while open keeps the handle usable until close */
    ramfs_expect(__test_status, "unlink open reg file", mr_fs_unlink("/reg"),
                 0);
    ramfs_expect(__test_status, "read after unlink",
                 mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "read after unlink data", io_ret, 5);

    /* Close file */
    ramfs_expect(__test_status, "close reg file", mr_fs_close(&file), 0);
    ramfs_expect(__test_status, "stat unlinked reg file",
                 fs_test_stat("/reg", &stat), -MR_ENOENT);
_exit:
    /* Unmount and verify all allocations were released */
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a FIFO with the default capacity */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/fifo"), 0);
    ret = mr_fs_open(&file, "/fifo", MR_O_RDWR);
    ramfs_expect(__test_status, "open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "fifo seek rejected",
                 mr_fs_lseek(&file, 0, MR_SEEK_SET), -MR_ESPIPE);

    /* Fill, drain partially, refill and wrap around the ring */
    ramfs_expect(__test_status, "fifo fill first",
                 mr_fs_write(&file, "ABCDEFGHIJKLMNOPQRST", 20), 20);
    ramfs_expect(__test_status, "fifo drain head", mr_fs_read(&file, buffer, 5),
                 5);
    ramfs_expect(__test_status, "fifo refill",
                 mr_fs_write(&file, "VWXYZ12345", 10), 10);
    ramfs_expect(__test_status, "fifo write clamped to space",
                 mr_fs_write(&file, "6789abcdef", 10), 7);
    ramfs_expect(__test_status, "fifo write when full",
                 mr_fs_write(&file, "x", 1), 0);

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
    ramfs_expect(__test_status, "fifo drained length", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret != RAMFS_FIFO_CAP_DEFAULT) {
        goto _close;
    }
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, full, RAMFS_FIFO_CAP_DEFAULT), 0);

    /* Empty FIFO reads return zero */
    ramfs_expect(__test_status, "fifo read empty",
                 mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Zero-length operations never touch the queue state */
    ramfs_expect(__test_status, "fifo write zero", mr_fs_write(&file, "x", 0),
                 0);
    ramfs_expect(__test_status, "fifo read zero", mr_fs_read(&file, buffer, 0),
                 0);

_close:
    /* Close file */
    ramfs_expect(__test_status, "close fifo", mr_fs_close(&file), 0);
_exit:
    /* FIFO nodes unlink like any other node */
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/fifo"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount reclaim ramfs", ret, 0);
    if (ret != 0) {
        return;
    }
    mounted = MR_TRUE;

    /* Grow, shrink, free, and unlink a fresh regular file on every cycle */
    for (i = 0; i < RAMFS_RECLAIM_CYCLES; i++) {
        mr_snprintf(path, sizeof(path), "/reclaim-%d", i);
        ret = mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT | MR_O_EXCL);
        ramfs_expect(__test_status, "create reclaim file", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        ramfs_expect(__test_status, "write reclaim prefix",
                     mr_fs_write(&file, "prefix", 6), 6);
        ramfs_expect(__test_status, "seek reclaim hole",
                     mr_fs_lseek(&file, 64, MR_SEEK_SET), 64);
        ramfs_expect(__test_status, "write reclaim tail",
                     mr_fs_write(&file, "tail", 4), 4);
        ramfs_expect(__test_status, "truncate reclaim middle",
                     mr_fs_ftruncate(&file, 3), 0);
        ramfs_expect(__test_status, "truncate reclaim empty",
                     mr_fs_ftruncate(&file, 0), 0);
        ramfs_expect(__test_status, "close reclaim file", mr_fs_close(&file),
                     0);
        ramfs_expect(__test_status, "unlink reclaim file", mr_fs_unlink(path),
                     0);
        ramfs_expect(__test_status, "reclaim path absent",
                     fs_test_stat(path, &stat), -MR_ENOENT);
    }
_exit:
    /* Close file */
    if (file.inode) {
        ramfs_expect(__test_status, "close reclaim cleanup", mr_fs_close(&file),
                     0);
    }
    if (mounted) {
        ramfs_expect(__test_status, "umount reclaim ramfs", mr_fs_umount("/"),
                     0);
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
    int cmp;

    cmp = mr_memcmp(actual, expected, size);

    MR_IGNORE(name);

    MR_TEST_EXPECT_EQ_INT(cmp, 0);
}

#if defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)
/* Create/destroy cycles for the FIFO reclaim test */
#define DEEP_FIFO_CYCLES                (8)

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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Create a FIFO and fill it to the exact capacity in one write */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/df-cap"), 0);
    ret = mr_fs_open(&file, "/df-cap", MR_O_RDWR);
    ramfs_expect(__test_status, "open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_write(&file, fill_a, RAMFS_FIFO_CAP_DEFAULT);
    ramfs_expect(__test_status, "exact capacity write", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "exact capacity read", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "exact capacity content", buffer,
                         fill_a, RAMFS_FIFO_CAP_DEFAULT);
    }
    ramfs_expect(__test_status, "read empty after drain",
                 mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Refill from the wrapped cursor position in one write */
    io_ret = mr_fs_write(&file, fill_b, RAMFS_FIFO_CAP_DEFAULT);
    ramfs_expect(__test_status, "wrapped exact write", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    io_ret = mr_fs_read(&file, buffer, RAMFS_FIFO_CAP_DEFAULT / 2);
    ramfs_expect(__test_status, "wrapped first half", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT / 2);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT / 2) {
        ramfs_mem_expect(__test_status, "wrapped first half content", buffer,
                         fill_b, RAMFS_FIFO_CAP_DEFAULT / 2);
    }
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "wrapped second half", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT / 2);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT / 2) {
        ramfs_mem_expect(__test_status, "wrapped second half content", buffer,
                         fill_b + RAMFS_FIFO_CAP_DEFAULT / 2,
                         RAMFS_FIFO_CAP_DEFAULT / 2);
    }

    /* A full FIFO rejects further data until it is drained again */
    io_ret = mr_fs_write(&file, fill_c, RAMFS_FIFO_CAP_DEFAULT);
    ramfs_expect(__test_status, "third exact write", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    ramfs_expect(__test_status, "write when full", mr_fs_write(&file, "x", 1),
                 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "third drain", io_ret, RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "third drain content", buffer, fill_c,
                         RAMFS_FIFO_CAP_DEFAULT);
    }

    /* Close file */
    ramfs_expect(__test_status, "close fifo", mr_fs_close(&file), 0);
_exit:
    /* Unlink file */
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/df-cap"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Park both cursors at a non-zero offset with an empty FIFO */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/df-wrap"), 0);
    ret = mr_fs_open(&file, "/df-wrap", MR_O_RDWR);
    ramfs_expect(__test_status, "open fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(
        __test_status, "fill to boundary",
        mr_fs_write(&file, deep_fifo_data24, sizeof(deep_fifo_data24) - 1),
        sizeof(deep_fifo_data24) - 1);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "drain to boundary", io_ret,
                 sizeof(deep_fifo_data24) - 1);
    if (io_ret == (mr_ssize_t)(sizeof(deep_fifo_data24) - 1)) {
        ramfs_mem_expect(__test_status, "boundary content", buffer,
                         deep_fifo_data24, sizeof(deep_fifo_data24) - 1);
    }

    /* An empty FIFO with the cursor at 24 still accepts a full write */
    ramfs_expect(
        __test_status, "split write",
        mr_fs_write(&file, deep_fifo_data16, sizeof(deep_fifo_data16) - 1),
        sizeof(deep_fifo_data16) - 1);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "split read", io_ret,
                 sizeof(deep_fifo_data16) - 1);
    if (io_ret == (mr_ssize_t)(sizeof(deep_fifo_data16) - 1)) {
        ramfs_mem_expect(__test_status, "split read content", buffer,
                         deep_fifo_data16, sizeof(deep_fifo_data16) - 1);
    }

    /* Fill completely, then rotate one byte through the full ring */
    ramfs_expect(__test_status, "fill complete",
                 mr_fs_write(&file, deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT),
                 RAMFS_FIFO_CAP_DEFAULT);
    ramfs_expect(__test_status, "write when full", mr_fs_write(&file, "x", 1),
                 0);
    io_ret = mr_fs_read(&file, buffer, 1);
    ramfs_expect(__test_status, "rotate read", io_ret, 1);
    if ((io_ret == 1) && (buffer[0] != deep_fifo_data32[0])) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], deep_fifo_data32[0]);
    }
    ramfs_expect(__test_status, "rotate write", mr_fs_write(&file, "Z", 1), 1);

    /* The rotated ring drains in order through a single wrapped read */
    mr_memcpy(expected, deep_fifo_data32 + 1, RAMFS_FIFO_CAP_DEFAULT - 1);
    expected[RAMFS_FIFO_CAP_DEFAULT - 1] = 'Z';
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "rotated drain", io_ret,
                 RAMFS_FIFO_CAP_DEFAULT);
    if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
        ramfs_mem_expect(__test_status, "rotated drain content", buffer,
                         expected, RAMFS_FIFO_CAP_DEFAULT);
    }
    ramfs_expect(__test_status, "rotated empty",
                 mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Close file */
    ramfs_expect(__test_status, "close fifo", mr_fs_close(&file), 0);
_exit:
    /* Unlink file */
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/df-wrap"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* One writer and two readers share a single queue */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/df-rd"), 0);
    ret = mr_fs_open(&writer, "/df-rd", MR_O_WRONLY);
    ramfs_expect(__test_status, "open writer", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader1, "/df-rd", MR_O_RDONLY);
    ramfs_expect(__test_status, "open reader1", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader2, "/df-rd", MR_O_RDONLY);
    ramfs_expect(__test_status, "open reader2", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Interleaved reads consume disjoint byte ranges */
    ramfs_expect(__test_status, "write five", mr_fs_write(&writer, "ABCDE", 5),
                 5);
    io_ret = mr_fs_read(&reader1, buffer, 2);
    ramfs_expect(__test_status, "reader1 partial", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "AB", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "AB", 2), 0);
    }
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "reader2 rest", io_ret, 3);
    if ((io_ret == 3) && (mr_memcmp(buffer, "CDE", 3) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "CDE", 3), 0);
    }
    ramfs_expect(__test_status, "reader1 empty",
                 mr_fs_read(&reader1, buffer, sizeof(buffer)), 0);

    /* Access mode violations are reported per handle */
    ramfs_expect(__test_status, "write on reader",
                 mr_fs_write(&reader1, "x", 1), -MR_EBADF);
    ramfs_expect(__test_status, "read on writer",
                 mr_fs_read(&writer, buffer, sizeof(buffer)), -MR_EBADF);

    /* Closing one reader keeps the remaining pair working */
    ramfs_expect(__test_status, "close reader1", mr_fs_close(&reader1), 0);
    ramfs_expect(__test_status, "write two", mr_fs_write(&writer, "FG", 2), 2);
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "reader2 after close", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "FG", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "FG", 2), 0);
    }
    ramfs_expect(__test_status, "write three", mr_fs_write(&writer, "HIJ", 3),
                 3);
    io_ret = mr_fs_read(&reader2, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "reader2 final", io_ret, 3);
    if ((io_ret == 3) && (mr_memcmp(buffer, "HIJ", 3) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "HIJ", 3), 0);
    }

    /* Close file */
    ramfs_expect(__test_status, "close reader2", mr_fs_close(&reader2), 0);
    ramfs_expect(__test_status, "close writer", mr_fs_close(&writer), 0);
_exit:
    if (writer.inode) {
        ramfs_expect(__test_status, "close writer cleanup",
                     mr_fs_close(&writer), 0);
    }
    if (reader1.inode) {
        ramfs_expect(__test_status, "close reader1 cleanup",
                     mr_fs_close(&reader1), 0);
    }
    if (reader2.inode) {
        ramfs_expect(__test_status, "close reader2 cleanup",
                     mr_fs_close(&reader2), 0);
    }
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/df-rd"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Two writers alternate on one queue with a single consumer */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/df-wr"), 0);
    ret = mr_fs_open(&writer1, "/df-wr", MR_O_WRONLY);
    ramfs_expect(__test_status, "open writer1", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&writer2, "/df-wr", MR_O_WRONLY);
    ramfs_expect(__test_status, "open writer2", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_fs_open(&reader, "/df-wr", MR_O_RDONLY);
    ramfs_expect(__test_status, "open reader", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Interleaved writes preserve the call order in the byte stream */
    ramfs_expect(__test_status, "writer1 three",
                 mr_fs_write(&writer1, "123", 3), 3);
    ramfs_expect(__test_status, "writer2 two", mr_fs_write(&writer2, "45", 2),
                 2);
    ramfs_expect(__test_status, "writer1 one", mr_fs_write(&writer1, "6", 1),
                 1);
    io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "drain interleave", io_ret, 6);
    if ((io_ret == 6) && (mr_memcmp(buffer, "123456", 6) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "123456", 6), 0);
    }

    /* Queued data outlives every handle being closed */
    ramfs_expect(__test_status, "writer2 tail", mr_fs_write(&writer2, "789", 3),
                 3);
    ramfs_expect(__test_status, "close writer1", mr_fs_close(&writer1), 0);
    ramfs_expect(__test_status, "close writer2", mr_fs_close(&writer2), 0);
    ramfs_expect(__test_status, "close reader", mr_fs_close(&reader), 0);
    ret = mr_fs_open(&reader, "/df-wr", MR_O_RDONLY);
    ramfs_expect(__test_status, "reopen reader", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "read after reopen", io_ret, 3);
    if ((io_ret == 3) && (mr_memcmp(buffer, "789", 3) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "789", 3), 0);
    }
    ramfs_expect(__test_status, "close reopened reader", mr_fs_close(&reader),
                 0);
_exit:
    /* Close file */
    if (writer1.inode) {
        ramfs_expect(__test_status, "close writer1 cleanup",
                     mr_fs_close(&writer1), 0);
    }
    if (writer2.inode) {
        ramfs_expect(__test_status, "close writer2 cleanup",
                     mr_fs_close(&writer2), 0);
    }
    if (reader.inode) {
        ramfs_expect(__test_status, "close reader cleanup",
                     mr_fs_close(&reader), 0);
    }
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/df-wr"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Queue some data and reopen with O_TRUNC */
    ramfs_expect(__test_status, "mkfifo", mr_fs_mkfifo("/df-fl"), 0);
    ret = mr_fs_open(&file, "/df-fl", MR_O_WRONLY);
    ramfs_expect(__test_status, "open writer", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "seed fifo", mr_fs_write(&file, "XY", 2), 2);
    ramfs_expect(__test_status, "close writer", mr_fs_close(&file), 0);

    /* O_TRUNC only applies to regular files and keeps FIFO data */
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDWR | MR_O_TRUNC);
    ramfs_expect(__test_status, "open trunc fifo", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "trunc keeps data", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "XY", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "XY", 2), 0);
    }

    /* Every seek base is rejected on a FIFO */
    ramfs_expect(__test_status, "seek set fifo",
                 mr_fs_lseek(&file, 0, MR_SEEK_SET), -MR_ESPIPE);
    ramfs_expect(__test_status, "seek cur fifo",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), -MR_ESPIPE);
    ramfs_expect(__test_status, "seek end fifo",
                 mr_fs_lseek(&file, 0, MR_SEEK_END), -MR_ESPIPE);

    /* The status reports a zero-length FIFO inode */
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "fstat fifo", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "fifo stat type", stat.type, MR_INODE_FIFO);
        ramfs_expect(__test_status, "fifo stat size", stat.size, 0);
    }

    /* Writes through the trunc-mode handle still work */
    ramfs_expect(__test_status, "write trunc fifo", mr_fs_write(&file, "Z", 1),
                 1);
    ramfs_expect(__test_status, "close trunc fifo", mr_fs_close(&file), 0);

    /* O_APPEND writes land on the queue like any other write */
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDONLY);
    ramfs_expect(__test_status, "open reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
        ramfs_expect(__test_status, "read queued", io_ret, 1);
        if ((io_ret == 1) && (buffer[0] != 'Z')) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'Z');
        }
        ramfs_expect(__test_status, "close reader", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/df-fl", MR_O_WRONLY | MR_O_APPEND);
    ramfs_expect(__test_status, "open append fifo", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "append fifo write",
                     mr_fs_write(&file, "W", 1), 1);
        ramfs_expect(__test_status, "close append fifo", mr_fs_close(&file), 0);
    }
    ret = mr_fs_open(&file, "/df-fl", MR_O_RDONLY);
    ramfs_expect(__test_status, "open final reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
        ramfs_expect(__test_status, "read appended", io_ret, 1);
        if ((io_ret == 1) && (buffer[0] != 'W')) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'W');
        }
        ramfs_expect(__test_status, "close final reader", mr_fs_close(&file),
                     0);
    }
_exit:
    /* Close file */
    if (file.inode) {
        ramfs_expect(__test_status, "close fifo cleanup", mr_fs_close(&file),
                     0);
    }
    ramfs_expect(__test_status, "unlink fifo", mr_fs_unlink("/df-fl"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Cycle a FIFO through create, dual open, full transfer and removal */
    for (i = 0; i < DEEP_FIFO_CYCLES; i++) {
        ramfs_expect(__test_status, "mkfifo cycle", mr_fs_mkfifo("/df-cycle"),
                     0);
        ret = mr_fs_open(&writer, "/df-cycle", MR_O_WRONLY);
        ramfs_expect(__test_status, "open cycle writer", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        ret = mr_fs_open(&reader, "/df-cycle", MR_O_RDONLY);
        ramfs_expect(__test_status, "open cycle reader", ret, 0);
        if (ret != 0) {
            goto _exit;
        }
        ramfs_expect(
            __test_status, "write cycle",
            mr_fs_write(&writer, deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT),
            RAMFS_FIFO_CAP_DEFAULT);
        io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
        ramfs_expect(__test_status, "read cycle", io_ret,
                     RAMFS_FIFO_CAP_DEFAULT);
        if (io_ret == RAMFS_FIFO_CAP_DEFAULT) {
            ramfs_mem_expect(__test_status, "read cycle content", buffer,
                             deep_fifo_data32, RAMFS_FIFO_CAP_DEFAULT);
        }
        ramfs_expect(__test_status, "close cycle writer", mr_fs_close(&writer),
                     0);
        ramfs_expect(__test_status, "close cycle reader", mr_fs_close(&reader),
                     0);
        ramfs_expect(__test_status, "unlink cycle", mr_fs_unlink("/df-cycle"),
                     0);
    }
_exit:
    /* Close file */
    if (writer.inode) {
        ramfs_expect(__test_status, "close writer cleanup",
                     mr_fs_close(&writer), 0);
    }
    if (reader.inode) {
        ramfs_expect(__test_status, "close reader cleanup",
                     mr_fs_close(&reader), 0);
    }
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
#if defined(MR_USE_MALLOC)
    /* Check heap information */
    heap_after = mr_heap_information(MR_TRUE);
    ramfs_expect(__test_status, "fifo heap restored",
                 heap_after.used_bytes == heap_before.used_bytes, MR_TRUE);
    ramfs_expect(__test_status, "fifo heap total kept",
                 heap_after.total_bytes == heap_before.total_bytes, MR_TRUE);
#endif /* defined(MR_USE_MALLOC) */
    return;
}

#endif /* defined(MR_USE_FS_RAMFS_FIFO) && (MR_CFG_FS_RAMFS_FIFO_SIZE == 32)   \
        */

/* Sparse write offset exercising a large zero-filled hole */
#define DEEP_HOLE_OFFSET                (100000)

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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Write four bytes at a large offset on a fresh file */
    ret = mr_fs_open(&file, "/df-hole", MR_O_RDWR | MR_O_CREAT);
    ramfs_expect(__test_status, "create hole file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "seek hole",
                 mr_fs_lseek(&file, DEEP_HOLE_OFFSET, MR_SEEK_SET),
                 DEEP_HOLE_OFFSET);
    ramfs_expect(__test_status, "write tail", mr_fs_write(&file, "TAIL", 4), 4);
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "stat hole file", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "hole size", stat.size,
                     DEEP_HOLE_OFFSET + 4);
    }

    /* Streaming the whole file back yields zeros and the tail only */
    ramfs_expect(__test_status, "seek head", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                 0);
    while ((io_ret = mr_fs_read(&file, chunk, sizeof(chunk))) > 0) {
        if (total == 0) {
            ramfs_mem_expect(__test_status, "hole prefix zeros", chunk, zeros,
                             sizeof(chunk));
        }
        mr_memcpy(last, chunk, (mr_size_t)io_ret);
        last_len = (mr_size_t)io_ret;
        total += io_ret;
    }
    ramfs_expect(__test_status, "hole stream total", total,
                 DEEP_HOLE_OFFSET + 4);
    if (total == DEEP_HOLE_OFFSET + 4) {
        ramfs_expect(__test_status, "hole tail chunk", (mr_int64_t)last_len,
                     (DEEP_HOLE_OFFSET + 4) % 64);
        if (last_len == 36U) {
            ramfs_mem_expect(__test_status, "hole tail content", last + 32,
                             "TAIL", 4);
        }
    }

    /* Reads at and beyond end of file return zero without moving data */
    ramfs_expect(__test_status, "read at eof",
                 mr_fs_read(&file, buffer, sizeof(buffer)), 0);
    ramfs_expect(__test_status, "seek past eof",
                 mr_fs_lseek(&file, DEEP_HOLE_OFFSET + 14, MR_SEEK_SET),
                 DEEP_HOLE_OFFSET + 14);
    ramfs_expect(__test_status, "read past eof",
                 mr_fs_read(&file, buffer, sizeof(buffer)), 0);

    /* Writing past the hole extends the file across the gap */
    ramfs_expect(__test_status, "write past eof", mr_fs_write(&file, "X", 1),
                 1);
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "stat extended", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "extended size", stat.size,
                     DEEP_HOLE_OFFSET + 15);
    }
    ramfs_expect(__test_status, "seek gap",
                 mr_fs_lseek(&file, DEEP_HOLE_OFFSET + 4, MR_SEEK_SET),
                 DEEP_HOLE_OFFSET + 4);
    io_ret = mr_fs_read(&file, buffer, 10);
    ramfs_expect(__test_status, "read gap", io_ret, 10);
    if (io_ret == 10) {
        ramfs_mem_expect(__test_status, "gap zeros", buffer, zeros, 10);
    }
    io_ret = mr_fs_read(&file, buffer, 1);
    ramfs_expect(__test_status, "read gap tail", io_ret, 1);
    if ((io_ret == 1) && (buffer[0] != 'X')) {
        MR_TEST_EXPECT_EQ_INT(buffer[0], 'X');
    }

    /* Close file */
    ramfs_expect(__test_status, "close hole file", mr_fs_close(&file), 0);
_exit:
    if (file.inode) {
        ramfs_expect(__test_status, "close hole cleanup", mr_fs_close(&file),
                     0);
    }
    ramfs_expect(__test_status, "unlink hole file", mr_fs_unlink("/df-hole"),
                 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* Seed a small file */
    ret = mr_fs_open(&file, "/df-bnd", MR_O_RDWR | MR_O_CREAT);
    ramfs_expect(__test_status, "create bounds file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "write seed",
                 mr_fs_write(&file, "0123456789", 10), 10);

    /* A write crossing the signed position limit is rejected */
    ramfs_expect(__test_status, "seek max",
                 mr_fs_lseek(&file, MR_INT64_MAX, MR_SEEK_SET), MR_INT64_MAX);
    ramfs_expect(__test_status, "write at max", mr_fs_write(&file, "A", 1),
                 -MR_ERANGE);

    /* A write ending exactly at the limit fails the allocation instead */
    ramfs_expect(__test_status, "seek below max",
                 mr_fs_lseek(&file, MR_INT64_MAX - 1, MR_SEEK_SET),
                 MR_INT64_MAX - 1);
    ramfs_expect(__test_status, "write to max", mr_fs_write(&file, "A", 1),
                 -MR_ENOMEM);

    /* Failed writes leave size, content and position untouched */
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "stat after failed writes", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "size kept", stat.size, 10);
    }
    ramfs_expect(__test_status, "position kept",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), MR_INT64_MAX - 1);

    /* Truncating to the allocation limit fails without touching the file */
    ramfs_expect(__test_status, "truncate max",
                 mr_fs_ftruncate(&file, MR_INT64_MAX), -MR_ENOMEM);
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "stat after failed truncate", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "truncate size kept", stat.size, 10);
    }
    ramfs_expect(__test_status, "seek head", mr_fs_lseek(&file, 0, MR_SEEK_SET),
                 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "read kept", io_ret, 10);
    if (io_ret == 10) {
        ramfs_mem_expect(__test_status, "content kept", buffer, "0123456789",
                         10);
    }

    /* After freeing the buffer a fresh hole write rebuilds the file */
    ramfs_expect(__test_status, "truncate zero", mr_fs_ftruncate(&file, 0), 0);
    ramfs_expect(__test_status, "seek rebuild",
                 mr_fs_lseek(&file, 50000, MR_SEEK_SET), 50000);
    ramfs_expect(__test_status, "write rebuild", mr_fs_write(&file, "R", 1), 1);
    ret = mr_fs_fstat(&file, &stat);
    ramfs_expect(__test_status, "stat rebuilt", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "rebuilt size", stat.size, 50001);
    }
    ramfs_expect(__test_status, "seek rebuilt head",
                 mr_fs_lseek(&file, 49999, MR_SEEK_SET), 49999);
    io_ret = mr_fs_read(&file, buffer, 2);
    ramfs_expect(__test_status, "read rebuilt", io_ret, 2);
    if (io_ret == 2) {
        ramfs_expect(__test_status, "rebuilt hole byte", buffer[0], 0);
        ramfs_expect(__test_status, "rebuilt data byte", buffer[1], 'R');
    }

    /* Close file */
    ramfs_expect(__test_status, "close bounds file", mr_fs_close(&file), 0);
_exit:
    if (file.inode) {
        ramfs_expect(__test_status, "close bounds cleanup", mr_fs_close(&file),
                     0);
    }
    ramfs_expect(__test_status, "unlink bounds file", mr_fs_unlink("/df-bnd"),
                 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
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
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* One writer handle and one later reader handle */
    ret = mr_fs_open(&first, "/df-two", MR_O_RDWR | MR_O_CREAT);
    ramfs_expect(__test_status, "create two file", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "first write", mr_fs_write(&first, "abcdef", 6),
                 6);
    ret = mr_fs_open(&second, "/df-two", MR_O_RDWR);
    ramfs_expect(__test_status, "open second handle", ret, 0);
    if (ret != 0) {
        goto _exit;
    }

    /* Each handle tracks its own position */
    io_ret = mr_fs_read(&second, buffer, 3);
    ramfs_expect(__test_status, "second read", io_ret, 3);
    if ((io_ret == 3) && (mr_memcmp(buffer, "abc", 3) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "abc", 3), 0);
    }
    ramfs_expect(__test_status, "first position kept",
                 mr_fs_lseek(&first, 0, MR_SEEK_CUR), 6);

    /* New bytes written by the first are visible to the second */
    ramfs_expect(__test_status, "first extend", mr_fs_write(&first, "XY", 2),
                 2);
    io_ret = mr_fs_read(&second, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "second sees growth", io_ret, 5);
    if ((io_ret == 5) && (mr_memcmp(buffer, "defXY", 5) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "defXY", 5), 0);
    }

    /* An external shrink strands the first handle at end of file */
    ramfs_expect(__test_status, "second shrink", mr_fs_ftruncate(&second, 2),
                 0);
    ramfs_expect(__test_status, "read stranded",
                 mr_fs_read(&first, buffer, sizeof(buffer)), 0);
    ramfs_expect(__test_status, "seek shrunk head",
                 mr_fs_lseek(&first, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&first, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "read shrunk", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "ab", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "ab", 2), 0);
    }

    /* A hole write after the shrink zero-fills only the new gap */
    ramfs_expect(__test_status, "seek hole two",
                 mr_fs_lseek(&first, 10, MR_SEEK_SET), 10);
    ramfs_expect(__test_status, "write hole two", mr_fs_write(&first, "Q", 1),
                 1);
    ret = mr_fs_fstat(&second, &stat);
    ramfs_expect(__test_status, "stat hole two", ret, 0);
    if (ret == 0) {
        ramfs_expect(__test_status, "hole two size", stat.size, 11);
    }
    ramfs_expect(__test_status, "seek second head",
                 mr_fs_lseek(&second, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&second, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "read hole two", io_ret, 11);
    if (io_ret == 11) {
        ramfs_expect(__test_status, "hole two head", buffer[0], 'a');
        ramfs_expect(__test_status, "hole two second", buffer[1], 'b');
        ramfs_mem_expect(__test_status, "hole two zeros", buffer + 2, zeros, 8);
        ramfs_expect(__test_status, "hole two tail", buffer[10], 'Q');
    }

    /* Close file */
    ramfs_expect(__test_status, "close first handle", mr_fs_close(&first), 0);
    ramfs_expect(__test_status, "close second handle", mr_fs_close(&second), 0);
_exit:
    if (first.inode) {
        ramfs_expect(__test_status, "close first cleanup", mr_fs_close(&first),
                     0);
    }
    if (second.inode) {
        ramfs_expect(__test_status, "close second cleanup",
                     mr_fs_close(&second), 0);
    }
    ramfs_expect(__test_status, "unlink two file", mr_fs_unlink("/df-two"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
    return;
}

MR_TEST(fs, ramfs_deep_regular_append_edges) {
    mr_ssize_t io_ret;
    mr_file_t reader;
    mr_file_t file;
    char buffer[8];
    mr_err_t ret;

    /* Check RamFS regular append edges */
    file = (mr_file_t)MR_FILE_INIT(file);
    reader = (mr_file_t)MR_FILE_INIT(reader);

    /* Mount RamFS */
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    ramfs_expect(__test_status, "mount ramfs", ret, 0);
    if (ret != 0) {
        return;
    }

    /* An append handle may also read from its own position */
    ret = mr_fs_open(&file, "/df-app", MR_O_RDWR | MR_O_CREAT | MR_O_APPEND);
    ramfs_expect(__test_status, "open append rdwr", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "append write one", mr_fs_write(&file, "12", 2),
                 2);
    ramfs_expect(__test_status, "append position after write",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), 2);
    ramfs_expect(__test_status, "seek before append read",
                 mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    io_ret = mr_fs_read(&file, buffer, sizeof(buffer));
    ramfs_expect(__test_status, "append handle read", io_ret, 2);
    if ((io_ret == 2) && (mr_memcmp(buffer, "12", 2) != 0)) {
        MR_TEST_EXPECT_EQ_INT(mr_memcmp(buffer, "12", 2), 0);
    }

    /* A zero-length append write keeps the current position untouched */
    ramfs_expect(__test_status, "seek append head",
                 mr_fs_lseek(&file, 0, MR_SEEK_SET), 0);
    ramfs_expect(__test_status, "append write zero", mr_fs_write(&file, "x", 0),
                 0);
    ramfs_expect(__test_status, "append position restored",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), 0);

    /* A non-empty append write still selects end of file */
    ramfs_expect(__test_status, "append write two", mr_fs_write(&file, "3", 1),
                 1);
    ramfs_expect(__test_status, "append position end",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), 3);

    /* O_TRUNC combined with O_APPEND empties the file before appending */
    ramfs_expect(__test_status, "close append handle", mr_fs_close(&file), 0);
    ret = mr_fs_open(&file, "/df-app", MR_O_WRONLY | MR_O_APPEND | MR_O_TRUNC);
    ramfs_expect(__test_status, "open append trunc", ret, 0);
    if (ret != 0) {
        goto _exit;
    }
    ramfs_expect(__test_status, "append after trunc",
                 mr_fs_write(&file, "T", 1), 1);
    ramfs_expect(__test_status, "append trunc position",
                 mr_fs_lseek(&file, 0, MR_SEEK_CUR), 1);
    ramfs_expect(__test_status, "close append trunc", mr_fs_close(&file), 0);

    /* The truncated file holds only the appended byte */
    ret = mr_fs_open(&reader, "/df-app", MR_O_RDONLY);
    ramfs_expect(__test_status, "open verify reader", ret, 0);
    if (ret == 0) {
        io_ret = mr_fs_read(&reader, buffer, sizeof(buffer));
        ramfs_expect(__test_status, "verify content", io_ret, 1);
        if ((io_ret == 1) && (buffer[0] != 'T')) {
            MR_TEST_EXPECT_EQ_INT(buffer[0], 'T');
        }
        ramfs_expect(__test_status, "close verify reader", mr_fs_close(&reader),
                     0);
    }
_exit:
    /* Close file */
    if (file.inode) {
        ramfs_expect(__test_status, "close file cleanup", mr_fs_close(&file),
                     0);
    }
    if (reader.inode) {
        ramfs_expect(__test_status, "close reader cleanup",
                     mr_fs_close(&reader), 0);
    }
    ramfs_expect(__test_status, "unlink app file", mr_fs_unlink("/df-app"), 0);
    ramfs_expect(__test_status, "umount ramfs", mr_fs_umount("/"), 0);
    return;
}

typedef enum ramfs_matrix_case {
    RAMFS_MATRIX_MKDIR_NESTED,
    RAMFS_MATRIX_RMDIR_REGULAR,
    RAMFS_MATRIX_RMDIR_MISSING,
    RAMFS_MATRIX_MKNOD_INVALID,
    RAMFS_MATRIX_OPEN_CREATE,
    RAMFS_MATRIX_OPEN_MISSING_PARENT,
    RAMFS_MATRIX_READ_EOF,
    RAMFS_MATRIX_WRITE_ZERO,
    RAMFS_MATRIX_READ_ZERO,
    RAMFS_MATRIX_SEEK_CUR,
    RAMFS_MATRIX_SEEK_END,
    RAMFS_MATRIX_SEEK_NEGATIVE,
    RAMFS_MATRIX_SEEK_INVALID,
    RAMFS_MATRIX_RENAME_REGULAR,
    RAMFS_MATRIX_RENAME_DIRECTORY,
    RAMFS_MATRIX_READDIR_EMPTY,
    RAMFS_MATRIX_READDIR_ONE,
    RAMFS_MATRIX_READDIR_END,
    RAMFS_MATRIX_FIFO_CREATE,
    RAMFS_MATRIX_FIFO_EMPTY,
    RAMFS_MATRIX_FIFO_ROUNDTRIP,
    RAMFS_MATRIX_SYNC_UNSUPPORTED,
} ramfs_matrix_case_t;

static void ramfs_matrix_expect(volatile mr_uint32_t *__test_status,
                                mr_int64_t actual, mr_int64_t expected) {
    MR_TEST_EXPECT_EQ_INT(actual, expected);
}

static mr_err_t ramfs_matrix_seed(mr_file_t *file, const char *path,
                                  const char *data, mr_size_t size) {
    mr_err_t ret;

    ret = mr_fs_open(file, path, MR_O_RDWR | MR_O_CREAT);
    if (ret != 0) {
        return ret;
    }
    ret = (mr_err_t)mr_fs_write(file, data, size);
    if (ret == (mr_err_t)size) {
        ret = mr_fs_close(file);
    }
    return ret;
}

static void ramfs_matrix_run(volatile mr_uint32_t *__test_status,
                             ramfs_matrix_case_t test_case) {
    mr_dirent_t dirent;
    mr_bool_t mounted;
    char buffer[16];
    mr_file_t file;
    mr_stat_t stat;
    mr_err_t ret;

    file = (mr_file_t)MR_FILE_INIT(file);

    mounted = MR_FALSE;
    ret = fs_test_mount_root("ramfs", 0, MR_NULL);
    ramfs_matrix_expect(__test_status, ret, 0);
    if (ret != 0) {
        return;
    }
    mounted = MR_TRUE;

    switch (test_case) {
        case RAMFS_MATRIX_MKDIR_NESTED: {
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/top"), 0);
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/top/child"), 0);
            ramfs_matrix_expect(__test_status,
                                fs_test_stat("/top/child", &stat), 0);
            break;
        }
        case RAMFS_MATRIX_RMDIR_REGULAR: {
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/file", "x", 1), 0);
            ramfs_matrix_expect(__test_status, mr_fs_rmdir("/file"),
                                -MR_ENOTDIR);
            break;
        }
        case RAMFS_MATRIX_RMDIR_MISSING: {
            ramfs_matrix_expect(__test_status, mr_fs_rmdir("/missing"),
                                -MR_ENOENT);
            break;
        }
        case RAMFS_MATRIX_MKNOD_INVALID: {
            ramfs_matrix_expect(__test_status,
                                mr_fs_mknod("/bad", MR_INODE_NONE, MR_NULL),
                                -MR_EINVAL);
            break;
        }
        case RAMFS_MATRIX_OPEN_CREATE: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/new", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            ramfs_matrix_expect(__test_status, fs_test_stat("/new", &stat), 0);
            break;
        }
        case RAMFS_MATRIX_OPEN_MISSING_PARENT: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/missing/new", MR_O_RDWR | MR_O_CREAT),
                -MR_ENOENT);
            break;
        }
        case RAMFS_MATRIX_READ_EOF: {
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/file", "x", 1), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/file", MR_O_RDONLY), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_lseek(&file, 1, MR_SEEK_SET), 1);
            ramfs_matrix_expect(__test_status, mr_fs_read(&file, buffer, 1), 0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_WRITE_ZERO: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(__test_status, mr_fs_write(&file, "x", 0), 0);
            ramfs_matrix_expect(__test_status, mr_fs_fstat(&file, &stat), 0);
            ramfs_matrix_expect(__test_status, stat.size, 0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_READ_ZERO: {
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/file", "x", 1), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/file", MR_O_RDONLY), 0);
            ramfs_matrix_expect(__test_status, mr_fs_read(&file, buffer, 0), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_lseek(&file, 0, MR_SEEK_CUR), 0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_SEEK_CUR: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_lseek(&file, 3, MR_SEEK_SET), 3);
            ramfs_matrix_expect(__test_status,
                                mr_fs_lseek(&file, 2, MR_SEEK_CUR), 5);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_SEEK_END: {
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/file", "abc", 3), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/file", MR_O_RDWR), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_lseek(&file, -1, MR_SEEK_END), 2);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_SEEK_NEGATIVE: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(
                __test_status, mr_fs_lseek(&file, -1, MR_SEEK_SET), -MR_EINVAL);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_SEEK_INVALID: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(__test_status, mr_fs_lseek(&file, 0, 99),
                                -MR_EINVAL);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_RENAME_REGULAR: {
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/old", "x", 1), 0);
            ramfs_matrix_expect(__test_status, mr_fs_rename("/old", "/new"), 0);
            ramfs_matrix_expect(__test_status, fs_test_stat("/old", &stat),
                                -MR_ENOENT);
            ramfs_matrix_expect(__test_status, fs_test_stat("/new", &stat), 0);
            break;
        }
        case RAMFS_MATRIX_RENAME_DIRECTORY: {
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/old"), 0);
            ramfs_matrix_expect(__test_status, mr_fs_rename("/old", "/new"), 0);
            ramfs_matrix_expect(__test_status, fs_test_stat("/new", &stat), 0);
            ramfs_matrix_expect(__test_status, stat.type, MR_INODE_DIR);
            break;
        }
        case RAMFS_MATRIX_READDIR_EMPTY: {
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/dir"), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/dir", MR_O_RDONLY), 0);
            ramfs_matrix_expect(__test_status, mr_fs_readdir(&file, &dirent),
                                0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_READDIR_ONE: {
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/dir"), 0);
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/dir/item", "x", 1),
                                0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/dir", MR_O_RDONLY), 0);
            ramfs_matrix_expect(__test_status, mr_fs_readdir(&file, &dirent),
                                1);
            MR_TEST_EXPECT_EQ_INT(mr_strcmp(dirent.name, "item"), 0);
            ramfs_matrix_expect(__test_status, dirent.type, MR_INODE_REG);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_READDIR_END: {
            ramfs_matrix_expect(__test_status, mr_fs_mkdir("/dir"), 0);
            ramfs_matrix_expect(__test_status,
                                ramfs_matrix_seed(&file, "/dir/item", "x", 1),
                                0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/dir", MR_O_RDONLY), 0);
            ramfs_matrix_expect(__test_status, mr_fs_readdir(&file, &dirent),
                                1);
            ramfs_matrix_expect(__test_status, mr_fs_readdir(&file, &dirent),
                                0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_FIFO_CREATE: {
#if defined(MR_USE_FS_RAMFS_FIFO)
            ramfs_matrix_expect(__test_status, mr_fs_mkfifo("/fifo"), 0);
            ret = fs_test_stat("/fifo", &stat);
            ramfs_matrix_expect(__test_status, ret, 0);
            if (ret == 0) {
                ramfs_matrix_expect(__test_status, stat.type, MR_INODE_FIFO);
            }
#else
            ramfs_matrix_expect(__test_status, mr_fs_mkfifo("/fifo"),
                                -MR_ENOSYS);
            ramfs_matrix_expect(__test_status, fs_test_stat("/fifo", &stat),
                                -MR_ENOENT);
#endif /* defined(MR_USE_FS_RAMFS_FIFO) */
            break;
        }
#if defined(MR_USE_FS_RAMFS_FIFO)
        case RAMFS_MATRIX_FIFO_EMPTY: {
            ramfs_matrix_expect(__test_status, mr_fs_mkfifo("/fifo"), 0);
            ramfs_matrix_expect(__test_status,
                                mr_fs_open(&file, "/fifo", MR_O_RDWR), 0);
            ramfs_matrix_expect(__test_status, mr_fs_read(&file, buffer, 1), 0);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        case RAMFS_MATRIX_FIFO_ROUNDTRIP: {
            ramfs_matrix_expect(__test_status, mr_fs_mkfifo("/fifo"), 0);
            ret = mr_fs_open(&file, "/fifo", MR_O_RDWR);
            ramfs_matrix_expect(__test_status, ret, 0);
            if (ret != 0) {
                break;
            }
            ramfs_matrix_expect(__test_status, mr_fs_write(&file, "x", 1), 1);
            ret = (mr_err_t)mr_fs_read(&file, buffer, 1);
            ramfs_matrix_expect(__test_status, ret, 1);
            if (ret == 1) {
                MR_TEST_EXPECT_EQ_INT(buffer[0], 'x');
            }
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
#endif /* defined(MR_USE_FS_RAMFS_FIFO) */
        case RAMFS_MATRIX_SYNC_UNSUPPORTED: {
            ramfs_matrix_expect(
                __test_status,
                mr_fs_open(&file, "/file", MR_O_RDWR | MR_O_CREAT), 0);
            ramfs_matrix_expect(__test_status, mr_fs_fsync(&file), -MR_ENOSYS);
            ramfs_matrix_expect(__test_status, mr_fs_ioctl(&file, 1, MR_NULL),
                                -MR_ENOSYS);
            ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
            break;
        }
        default: {
            ramfs_matrix_expect(__test_status, MR_FALSE, MR_TRUE);
            break;
        }
    }

    if (file.inode) {
        ramfs_matrix_expect(__test_status, mr_fs_close(&file), 0);
    }
    if (mounted) {
        ramfs_matrix_expect(__test_status, mr_fs_umount("/"), 0);
    }
}

#define RAMFS_MATRIX_CASE(_name, _case)                                        \
    MR_TEST(fs_matrix, _name) {                                                \
        /* Run file system case */                                             \
        ramfs_matrix_run(__test_status, _case);                                \
    }

RAMFS_MATRIX_CASE(mkdir_nested, RAMFS_MATRIX_MKDIR_NESTED)
RAMFS_MATRIX_CASE(rmdir_regular, RAMFS_MATRIX_RMDIR_REGULAR)
RAMFS_MATRIX_CASE(rmdir_missing, RAMFS_MATRIX_RMDIR_MISSING)
RAMFS_MATRIX_CASE(mknod_invalid, RAMFS_MATRIX_MKNOD_INVALID)
RAMFS_MATRIX_CASE(open_create, RAMFS_MATRIX_OPEN_CREATE)
RAMFS_MATRIX_CASE(open_missing_parent, RAMFS_MATRIX_OPEN_MISSING_PARENT)
RAMFS_MATRIX_CASE(read_eof, RAMFS_MATRIX_READ_EOF)
RAMFS_MATRIX_CASE(write_zero, RAMFS_MATRIX_WRITE_ZERO)
RAMFS_MATRIX_CASE(read_zero, RAMFS_MATRIX_READ_ZERO)
RAMFS_MATRIX_CASE(seek_cur, RAMFS_MATRIX_SEEK_CUR)
RAMFS_MATRIX_CASE(seek_end, RAMFS_MATRIX_SEEK_END)
RAMFS_MATRIX_CASE(seek_negative, RAMFS_MATRIX_SEEK_NEGATIVE)
RAMFS_MATRIX_CASE(seek_invalid, RAMFS_MATRIX_SEEK_INVALID)
RAMFS_MATRIX_CASE(rename_regular, RAMFS_MATRIX_RENAME_REGULAR)
RAMFS_MATRIX_CASE(rename_directory, RAMFS_MATRIX_RENAME_DIRECTORY)
RAMFS_MATRIX_CASE(readdir_empty, RAMFS_MATRIX_READDIR_EMPTY)
RAMFS_MATRIX_CASE(readdir_one, RAMFS_MATRIX_READDIR_ONE)
RAMFS_MATRIX_CASE(readdir_end, RAMFS_MATRIX_READDIR_END)
RAMFS_MATRIX_CASE(fifo_create, RAMFS_MATRIX_FIFO_CREATE)
#if defined(MR_USE_FS_RAMFS_FIFO)
RAMFS_MATRIX_CASE(fifo_empty, RAMFS_MATRIX_FIFO_EMPTY)
RAMFS_MATRIX_CASE(fifo_roundtrip, RAMFS_MATRIX_FIFO_ROUNDTRIP)
#endif /* defined(MR_USE_FS_RAMFS_FIFO) */
RAMFS_MATRIX_CASE(sync_unsupported, RAMFS_MATRIX_SYNC_UNSUPPORTED)

#undef RAMFS_MATRIX_CASE

#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) &&                        \
          defined(MR_USE_FS_RAMFS) */
