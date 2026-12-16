/* SPDX-License-Identifier: Apache-2.0 */
#include "benchmark.h"
#if defined(MR_USE_FS_RAMFS)
#include <mrX.h>

/* Use an exclusive scratch file on a writable benchmark volume. */
mr_bool_t bench_vfs(const mr_benchmark_t *bench) {
    const char *path = "/mrx-benchmark.tmp";
    mr_file_t file = MR_FILE_INIT(file);
    char data[64] = {0};
    mr_uint32_t i, a, b, c;
    mr_bool_t ok = MR_FALSE;
    mr_bool_t opened = MR_TRUE;

    if (mr_fs_open(&file, path, MR_O_RDWR | MR_O_CREAT | MR_O_EXCL)) {
        return MR_FALSE;
    }
    if (mr_fs_write(&file, data, sizeof(data)) != sizeof(data)) {
        goto out;
    }
    for (i = 0; i < bench->samples; i++) {
        a = bench->now();
        if (mr_fs_close(&file)) {
            goto out;
        }
        b = bench->now();
        if (mr_fs_open(&file, path, MR_O_RDWR)) {
            opened = MR_FALSE;
            goto out;
        }
        c = bench->now();
        bench->emit("vfs.close", b - a, 1, 0);
        bench->emit("vfs.open", c - b, 1, 0);
        a = bench->now();
        if (mr_fs_write(&file, data, sizeof(data)) != sizeof(data)) {
            goto out;
        }
        b = bench->now();
        if (mr_fs_lseek(&file, 0, MR_SEEK_SET) != 0) {
            goto out;
        }
        bench->emit("vfs.write.64", b - a, 1, sizeof(data));
        a = bench->now();
        if (mr_fs_read(&file, data, sizeof(data)) != sizeof(data)) {
            goto out;
        }
        b = bench->now();
        bench->emit("vfs.read.64", b - a, 1, sizeof(data));
    }
    ok = MR_TRUE;
out:
    if (opened && mr_fs_close(&file)) {
        ok = MR_FALSE;
    }
    return mr_fs_unlink(path) == 0 && ok;
}
#endif
