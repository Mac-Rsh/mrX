/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_MODULE_XSTORE)
#include <mrX/libc/mr_sprintf.h>
#include <mrX/libc/mr_string.h>
#include <mrX/modules/xstore/mr_xstore.h>

/* Mock ECC flash */

#define TEST_FLASH_MAX_SIZE             (4096U)
#define TEST_FLASH_MAX_SECTORS          (16U)

typedef struct test_mock_flash {
    mr_uint8_t mem[TEST_FLASH_MAX_SIZE];
    mr_uint8_t programmed[TEST_FLASH_MAX_SIZE];
    mr_uint32_t erase_cnt[TEST_FLASH_MAX_SECTORS];
    mr_uint32_t total_size;
    mr_uint32_t sector_size;
    mr_uint32_t program_size;
    mr_uint8_t erased_value[4];
    mr_uint32_t read_calls;
    mr_uint32_t program_calls;
    mr_uint32_t erase_calls;
    mr_uint32_t lock_calls;
    mr_uint32_t unlock_calls;
    mr_bool_t strict_ecc_violated;

    /* Fault injection controls */
    mr_bool_t power_cut_enabled;
    mr_bool_t erase_corrupt_tail;
    mr_uint32_t write_ops_seen;
    mr_uint32_t cut_at_op;
    mr_uint32_t partial_bytes;
    mr_bool_t power_dead;
    mr_uint32_t fail_read_after_program;
    mr_bool_t fail_read_at_partition_start;
} test_mock_flash_t;

static void mock_fill_erased(test_mock_flash_t *mf, mr_uint64_t offset,
                             mr_size_t size) {
    mr_size_t i;

    for (i = 0U; i < size; i++) {
        mf->mem[offset + i] = mf->erased_value[(offset + i) & 3ULL];
    }
}

static void mock_flash_reset_pat(test_mock_flash_t *mf, mr_uint32_t sector_size,
                                 mr_uint32_t sector_count,
                                 mr_uint32_t program_size,
                                 const mr_uint8_t erased_value[4]) {
    mr_memset(mf, 0, sizeof(*mf));
    mf->sector_size = sector_size;
    mf->total_size = sector_size * sector_count;
    mf->program_size = program_size;
    mr_memcpy(mf->erased_value, erased_value, 4U);
    mock_fill_erased(mf, 0ULL, mf->total_size);
}

static void mock_flash_reset(test_mock_flash_t *mf, mr_uint32_t sector_size,
                             mr_uint32_t sector_count, mr_uint32_t program_size,
                             mr_uint8_t erased_byte) {
    mr_uint8_t pat[4] = {erased_byte, erased_byte, erased_byte, erased_byte};

    mock_flash_reset_pat(mf, sector_size, sector_count, program_size, pat);
}

static mr_ssize_t mock_read(void *priv, mr_uint64_t offset, void *buf,
                            mr_size_t size) {
    test_mock_flash_t *mf;

    mf = (test_mock_flash_t *)priv;

    if ((offset > mf->total_size) || (size > (mf->total_size - offset))) {
        return -MR_EINVAL;
    }
    mf->read_calls++;
    if (mf->fail_read_at_partition_start && (offset == 0ULL)) {
        mf->fail_read_at_partition_start = MR_FALSE;
        return -MR_EIO;
    }
    if ((mf->fail_read_after_program > 0U)
        && (mf->program_calls >= mf->fail_read_after_program)) {
        mf->fail_read_after_program = 0U;
        return -MR_EIO;
    }
    mr_memcpy(buf, &mf->mem[offset], size);
    return (mr_ssize_t)size;
}

static mr_ssize_t mock_program(void *priv, mr_uint64_t offset, const void *buf,
                               mr_size_t size) {
    test_mock_flash_t *mf;
    const mr_uint8_t *src;
    mr_size_t i, n;

    mf = (test_mock_flash_t *)priv;
    src = (const mr_uint8_t *)buf;

    if (mf->power_dead == MR_TRUE) {
        return -MR_EIO;
    }
    if ((offset > mf->total_size) || (size > (mf->total_size - offset))) {
        return -MR_EINVAL;
    }
    /* Check program alignment */
    if (((offset % mf->program_size) != 0ULL)
        || ((size % mf->program_size) != 0U)) {
        mf->strict_ecc_violated = MR_TRUE;
        return -MR_EINVAL;
    }
    /* Reject repeated programming */
    for (i = 0U; i < size; i++) {
        if (mf->programmed[offset + i] != 0U) {
            mf->strict_ecc_violated = MR_TRUE;
            return -MR_EIO;
        }
    }

    mf->program_calls++;
    mf->write_ops_seen++;
    if ((mf->power_cut_enabled == MR_TRUE)
        && (mf->write_ops_seen >= mf->cut_at_op)) {
        n = mf->partial_bytes;
        if (n > size) {
            n = size;
        }
        for (i = 0U; i < n; i++) {
            mf->mem[offset + i] = src[i];
            mf->programmed[offset + i] = 1U;
        }
        mf->power_dead = MR_TRUE;
        return -MR_EIO;
    }

    for (i = 0U; i < size; i++) {
        mf->mem[offset + i] = src[i];
        mf->programmed[offset + i] = 1U;
    }
    return (mr_ssize_t)size;
}

static mr_err_t mock_erase(void *priv, mr_uint64_t offset, mr_uint64_t size) {
    test_mock_flash_t *mf;
    mr_size_t body_off, n;
    mr_uint32_t sec;

    mf = (test_mock_flash_t *)priv;

    if (mf->power_dead == MR_TRUE) {
        return -MR_EIO;
    }
    if ((offset > mf->total_size) || (size > (mf->total_size - offset))
        || ((offset % mf->sector_size) != 0ULL)
        || ((size % mf->sector_size) != 0ULL)) {
        return -MR_EINVAL;
    }

    mf->erase_calls++;
    mf->write_ops_seen++;
    if ((mf->power_cut_enabled == MR_TRUE)
        && (mf->write_ops_seen >= mf->cut_at_op)) {
        if (mf->erase_corrupt_tail == MR_TRUE) {
            /* Corrupt record area */
            body_off = 32U;
            if (body_off < (mr_size_t)size) {
                mr_memset(&mf->mem[offset + body_off],
                          (int)(mf->erased_value[0] ^ 0x5AU),
                          (mr_size_t)size - body_off);
                mr_memset(&mf->programmed[offset + body_off], 0,
                          (mr_size_t)size - body_off);
            }
        } else {
            /* Corrupt sector header */
            n = mf->partial_bytes;
            if (n == 0U) {
                n = 8U;
            }
            if (n > (mr_size_t)size) {
                n = (mr_size_t)size;
            }
            mr_memset(&mf->mem[offset], (int)(mf->erased_value[0] ^ 0x5AU), n);
            mr_memset(&mf->programmed[offset], 0, n);
        }
        mf->power_dead = MR_TRUE;
        return -MR_EIO;
    }

    mock_fill_erased(mf, offset, (mr_size_t)size);
    mr_memset(&mf->programmed[offset], 0, (mr_size_t)size);
    sec = (mr_uint32_t)(offset / mf->sector_size);
    if (sec < TEST_FLASH_MAX_SECTORS) {
        mf->erase_cnt[sec]++;
    }
    return 0;
}

static void mock_lock(void *priv) {
    test_mock_flash_t *mf;

    mf = (test_mock_flash_t *)priv;

    mf->lock_calls++;
}

static void mock_unlock(void *priv) {
    test_mock_flash_t *mf;

    mf = (test_mock_flash_t *)priv;

    mf->unlock_calls++;
}

static const mr_xstore_ops_t mock_ops = {
    .read = mock_read,
    .program = mock_program,
    .erase = mock_erase,
    .lock = mock_lock,
    .unlock = mock_unlock,
};

static void make_config(mr_xstore_config_t *config, const test_mock_flash_t *mf,
                        mr_uint64_t offset, mr_uint64_t size) {
    config->offset = offset;
    config->size = size;
    config->sector_size = mf->sector_size;
    config->program_size = mf->program_size;
    mr_memcpy(config->erased_value, mf->erased_value,
              sizeof(config->erased_value));
    config->defaults = MR_NULL;
    config->default_count = 0U;
}

MR_TEST(xstore, lifecycle_and_validation) {
    mr_xstore_config_t config;
    test_mock_flash_t mf;
    mr_xstore_t store;
    mr_xstore_t *dyn;

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 4U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 1024ULL);

    /* Reject single sector */
    config.size = 256ULL;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                          -MR_EINVAL);

    /* Reject invalid program size */
    config.size = 1024ULL;
    config.program_size = 6U;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                          -MR_EINVAL);

    /* Reject unaligned size */
    config.program_size = 8U;
    config.size = 600ULL;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                          -MR_EINVAL);

    /* Reject 32-bit usable capacity overflow */
    config.sector_size = 4096U;
    config.size = 0x104000000ULL;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                          -MR_EINVAL);

    /* Reject duplicate default keys */
    {
        static const mr_xstore_default_t dup_defs[] = {
            {.key = "dup", .val = "a", .len = 1U},
            {.key = "dup", .val = "b", .len = 1U},
        };
        make_config(&config, &mf, 0ULL, 1024ULL);
        config.defaults = dup_defs;
        config.default_count = MR_ARRAY_SIZE(dup_defs);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                              -MR_EINVAL);
    }

    /* Check static lifecycle */
    make_config(&config, &mf, 0ULL, 1024ULL);
    config.size = 1024ULL;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_PTR(mr_xstore_get(&store), &store);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_put(&store), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Check dynamic lifecycle */
    dyn = mr_xstore_create(&config, &mock_ops, &mf);
    MR_TEST_ASSERT_NE_PTR(dyn, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(dyn), 0);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);
}

/* Iteration context */

typedef struct test_iter_ctx {
    mr_uint32_t count;
    mr_uint32_t stop_at;
    mr_size_t total_val_len;
} test_iter_ctx_t;

static int test_iter_cb(const char *key, mr_size_t val_len, void *param) {
    test_iter_ctx_t *ctx;

    ctx = (test_iter_ctx_t *)param;

    MR_IGNORE(key);
    ctx->count++;
    ctx->total_val_len += val_len;
    if ((ctx->stop_at > 0U) && (ctx->count >= ctx->stop_at)) {
        return 42;
    }
    return 0;
}

MR_TEST(xstore, basic_crud_and_skip_unchanged) {
    mr_xstore_config_t config;
    mr_uint32_t prog_before;
    test_mock_flash_t mf;
    test_iter_ctx_t iter;
    mr_xstore_stat_t st;
    mr_xstore_t store;
    char buf[32];

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 4U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 1024ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Empty store queries */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "device.name"), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "device.name", buf, sizeof(buf)),
        -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "device.name"), -MR_ENOENT);

    /* Write and read */
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "device.name", "mrX-node", 8U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "device.name"), MR_TRUE);
    /* Query value length */
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "device.name", MR_NULL, 0U), 8);
    /* Check short buffer */
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "device.name", buf, 4U),
                          -MR_ERANGE);
    /* Full read */
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "device.name", buf, sizeof(buf)), 8);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "mrX-node", 8U), 0);

    /* Check unchanged write */
    prog_before = mf.program_calls;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "device.name", "mrX-node", 8U), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);

    /* Check zero-length value */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "flag.empty", MR_NULL, 0U),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "flag.empty"), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "flag.empty", buf, sizeof(buf)), 0);

    /* Update existing key */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "device.name", "node-v2", 7U),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "device.name", buf, sizeof(buf)), 7);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "node-v2", 7U), 0);

    /* Check iteration and early stop */
    mr_memset(&iter, 0, sizeof(iter));
    MR_TEST_ASSERT_EQ_INT(mr_xstore_foreach(&store, test_iter_cb, &iter), 0);
    MR_TEST_ASSERT_EQ_UINT(iter.count, 2U);
    MR_TEST_ASSERT_EQ_UINT((mr_uint32_t)iter.total_val_len, 7U);

    /* Init test data */
    mr_memset(&iter, 0, sizeof(iter));
    iter.stop_at = 1U;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_foreach(&store, test_iter_cb, &iter), 42);
    MR_TEST_ASSERT_EQ_UINT(iter.count, 1U);

    /* Check statistics */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_stat(&store, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.sector_count, 4U);
    MR_TEST_ASSERT_EQ_UINT(st.key_count, 2U);
    MR_TEST_ASSERT_GT_UINT(st.used_bytes, 0U);

    /* Remove key */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "device.name"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "device.name"), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "device.name"), -MR_ENOENT);

    /* Check persistence */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "device.name"), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "flag.empty"), MR_TRUE);

    /* Check clear */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_clear(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "flag.empty"), MR_FALSE);

    /* Check lock balance */
    MR_TEST_ASSERT_EQ_UINT(mf.lock_calls, mf.unlock_calls);
    MR_TEST_ASSERT_GT_UINT(mf.lock_calls, 0U);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, flash_variants_prog_size_and_erased_zero) {
    static const mr_uint32_t prog_sizes[] = {1U, 4U, 8U, 16U, 32U};
    static const mr_uint8_t erased_pats[][4] = {
        {0xFFU, 0xFFU, 0xFFU, 0xFFU}, /* Standard SPI NOR */
        {0x00U, 0x00U, 0x00U, 0x00U}, /* Zero-erased Flash */
        {0x39U, 0xE3U, 0x39U, 0xE3U}, /* WCH CH32 16-bit 0xE339 pattern */
        {0xE9U, 0xA5U, 0x5AU, 0x12U}, /* Arbitrary 4-byte asymmetric pattern */
    };
    mr_uint32_t val_in, val_out, i;
    mr_xstore_config_t config;
    test_mock_flash_t mf;
    mr_xstore_t store;
    mr_size_t pi, ei;

    /* Write test data */
    for (pi = 0U; pi < MR_ARRAY_SIZE(prog_sizes); pi++) {
        for (ei = 0U; ei < MR_ARRAY_SIZE(erased_pats); ei++) {
            val_in = 0x12345678U;
            val_out = 0U;

            mock_flash_reset_pat(&mf, 512U, 3U, prog_sizes[pi],
                                 erased_pats[ei]);
            make_config(&config, &mf, 0ULL, 1536ULL);
            MR_TEST_ASSERT_EQ_INT(
                mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

            for (i = 0U; i < 25U; i++) {
                val_in = 0xA5000000U + i;
                MR_TEST_ASSERT_EQ_INT(
                    mr_xstore_write(&store, "counter", &val_in, sizeof(val_in)),
                    0);
            }
            MR_TEST_ASSERT_EQ_INT(
                mr_xstore_write(&store, "keep.me", "hello", 5U), 0);
            /* Remount and verify */
            MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
            MR_TEST_ASSERT_EQ_INT(
                mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

            MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "counter",
                                                      &val_out,
                                                      sizeof(val_out)),
                                  (int)sizeof(val_out));
            MR_TEST_ASSERT_EQ_UINT(val_out, val_in);
            MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "keep.me"), MR_TRUE);
            MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

            MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
        }
    }
}

MR_TEST(xstore, gc_wear_leveling_and_no_resurrection) {
    mr_uint32_t min_erase, max_erase;
    mr_xstore_config_t config;
    test_mock_flash_t mf;
    mr_uint32_t out_val;
    mr_xstore_t store;
    mr_uint32_t i;

    out_val = 0U;

    /* 4 sectors x 256B = 1024B */
    mock_flash_reset(&mf, 256U, 4U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 1024ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Delete a key before GC */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "ghost", "old", 3U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "anchor", "stable", 6U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "ghost"), 0);

    /* Force repeated GC cycles */
    for (i = 0U; i < 80U; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "seq", &i, sizeof(i)), 0);
    }

    /* Check live and deleted keys */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "ghost"), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "anchor"), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "seq", &out_val, sizeof(out_val)),
        (int)sizeof(out_val));
    MR_TEST_ASSERT_EQ_UINT(out_val, 79U);

    /* Check erase count spread */
    min_erase = MR_UINT32_MAX;
    max_erase = 0U;
    for (i = 0U; i < 4U; i++) {
        if (mf.erase_cnt[i] < min_erase) {
            min_erase = mf.erase_cnt[i];
        }
        if (mf.erase_cnt[i] > max_erase) {
            max_erase = mf.erase_cnt[i];
        }
    }
    MR_TEST_ASSERT_GT_UINT(min_erase, 0U);
    MR_TEST_ASSERT_LE_UINT(max_erase - min_erase, 2U);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, power_loss_injection_during_write_and_gc) {
    mr_uint32_t new_val, after_val, got;
    mr_uint32_t i, cut_op, partial, v;
    test_mock_flash_t base_mf, mf;
    mr_xstore_config_t config;
    mr_xstore_t store, s;
    char fixed_buf[16];
    mr_err_t set_ret;

    /* Fill store to force GC */
    mock_flash_reset(&base_mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &base_mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &base_mf),
                          0);

    /* Write XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k.fixed", "STATIC", 6U), 0);
    for (i = 0U; i < 6U; i++) {
        v = 100U + i;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k.mut", &v, sizeof(v)),
                              0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Sweep power cuts */
    for (cut_op = 1U; cut_op <= 20U; cut_op++) {
        for (partial = 0U; partial <= 7U; partial += 3U) {
            mf = base_mf;
            after_val = 1234U;
            new_val = 999U;
            got = 0U;

            make_config(&config, &mf, 0ULL, 512ULL);
            MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&s, &config, &mock_ops, &mf),
                                  0);

            /* Inject GC power cut */
            mf.write_ops_seen = 0U;
            mf.power_cut_enabled = MR_TRUE;
            mf.cut_at_op = cut_op;
            mf.partial_bytes = partial;
            mf.power_dead = MR_FALSE;

            set_ret = mr_xstore_write(&s, "k.mut", &new_val, sizeof(new_val));
            MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&s), 0);

            /* Restore power and remount */
            mf.power_cut_enabled = MR_FALSE;
            mf.power_dead = MR_FALSE;
            MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&s, &config, &mock_ops, &mf),
                                  0);

            /* Check untouched key */
            MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&s, "k.fixed", fixed_buf,
                                                      sizeof(fixed_buf)),
                                  6);
            MR_TEST_ASSERT_EQ_INT(mr_memcmp(fixed_buf, "STATIC", 6U), 0);

            /* Check atomic value (old or new) */
            MR_TEST_ASSERT_EQ_INT(
                (int)mr_xstore_read(&s, "k.mut", &got, sizeof(got)),
                (int)sizeof(got));
            if (set_ret == 0) {
                MR_TEST_ASSERT_EQ_UINT(got, new_val);
            } else {
                MR_TEST_ASSERT_EQ_INT((got == 105U) || (got == new_val), 1);
            }

            /* Check recovery write */
            MR_TEST_ASSERT_EQ_INT(
                mr_xstore_write(&s, "k.mut", &after_val, sizeof(after_val)), 0);
            MR_TEST_ASSERT_EQ_INT(
                (int)mr_xstore_read(&s, "k.mut", &got, sizeof(got)),
                (int)sizeof(got));
            MR_TEST_ASSERT_EQ_UINT(got, after_val);
            MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

            MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&s), 0);
        }
    }
}

MR_TEST(xstore, partition_full_preserves_data) {
    mr_uint32_t erase_before, prog_before;
    mr_uint8_t payload[48], out[48];
    mr_xstore_config_t config;
    mr_uint32_t inserted;
    test_mock_flash_t mf;
    mr_xstore_t store;
    mr_uint32_t i;
    mr_err_t ret;
    char key[16];

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Init test data */
    mr_memset(payload, 0xAB, sizeof(payload));
    inserted = 0U;
    for (i = 0U; i < 20U; i++) {
        mr_sprintf(key, "item.%u", (unsigned)i);
        ret = mr_xstore_write(&store, key, payload, sizeof(payload));
        if (ret != 0) {
            break;
        }
        inserted++;
    }

    /* Check partition full preserves data */
    MR_TEST_ASSERT_EQ_INT(ret, -MR_ENOMEM);
    MR_TEST_ASSERT_GE_UINT(inserted, 2U);

    /* Check full-store retry */
    erase_before = mf.erase_calls;
    prog_before = mf.program_calls;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "overflow", payload, sizeof(payload)),
        -MR_ENOMEM);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, erase_before);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);

    /* Check existing keys */
    for (i = 0U; i < inserted; i++) {
        mr_sprintf(key, "item.%u", (unsigned)i);
        MR_TEST_ASSERT_EQ_INT(
            (int)mr_xstore_read(&store, key, out, sizeof(out)),
            (int)sizeof(out));
        MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, payload, sizeof(out)), 0);
    }

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, review_fault_hardening) {
    mr_uint32_t i, cut_op, v, new_v, got;
    mr_uint32_t v1, v2, prog_before;
    test_mock_flash_t base_mf, mf;
    mr_xstore_config_t config;
    char keep_buf[8], buf[16];
    mr_xstore_t store, s;

    /* Check GC erase recovery */
    mock_flash_reset(&base_mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &base_mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &base_mf),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k.keep", "SAFE", 4U), 0);
    for (i = 0U; i < 6U; i++) {
        v = 10U + i;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k.hot", &v, sizeof(v)),
                              0);
    }

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Check review fault hardening */
    for (cut_op = 1U; cut_op <= 22U; cut_op++) {
        mf = base_mf;
        new_v = 777U;
        got = 0U;

        make_config(&config, &mf, 0ULL, 512ULL);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&s, &config, &mock_ops, &mf), 0);

        mf.write_ops_seen = 0U;
        mf.power_cut_enabled = MR_TRUE;
        mf.erase_corrupt_tail = MR_TRUE;
        mf.cut_at_op = cut_op;
        mf.power_dead = MR_FALSE;

        /* Allow torn write failure */
        mr_xstore_write(&s, "k.hot", &new_v, sizeof(new_v));
        MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&s), 0);

        mf.power_cut_enabled = MR_FALSE;
        mf.power_dead = MR_FALSE;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&s, &config, &mock_ops, &mf), 0);

        MR_TEST_ASSERT_EQ_INT(
            (int)mr_xstore_read(&s, "k.keep", keep_buf, sizeof(keep_buf)), 4);
        MR_TEST_ASSERT_EQ_INT(mr_memcmp(keep_buf, "SAFE", 4U), 0);
        MR_TEST_ASSERT_EQ_INT(
            (int)mr_xstore_read(&s, "k.hot", &got, sizeof(got)),
            (int)sizeof(got));
        MR_TEST_ASSERT_EQ_INT((got == 15U) || (got == 777U), 1);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&s), 0);
    }

    /* Check that a read failure before commit leaves the old value intact */
    v1 = 111U;
    v2 = 222U;
    got = 0U;

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "x", &v1, sizeof(v1)), 0);

    /* Write XStore */
    prog_before = mf.program_calls;
    mf.fail_read_after_program = prog_before;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "x", &v2, sizeof(v2)),
                          -MR_EIO);
    MR_TEST_ASSERT_EQ_UINT(mf.fail_read_after_program, 0U);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, 0U);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "x", &got, sizeof(got)),
                          (int)sizeof(got));
    MR_TEST_ASSERT_EQ_UINT(got, v1);

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
    /* Fail the first read after programming starts, during cache update */
    mf.fail_read_after_program = prog_before + 1U;
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "x", &v2, sizeof(v2)), 0);
#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
    /* Check review fault hardening */
    MR_TEST_ASSERT_EQ_UINT(mf.fail_read_after_program, 0U);
    MR_TEST_ASSERT_EQ_INT(store.cache_complete, MR_FALSE);
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "x", &got, sizeof(got)),
                          (int)sizeof(got));
    MR_TEST_ASSERT_EQ_UINT(got, v2);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Check clear recovery */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "a", "old", 3U), 0);

    /* Fail second sector erase */
    mf.write_ops_seen = 0U;
    mf.power_cut_enabled = MR_TRUE;
    mf.cut_at_op = 2U;
    mf.power_dead = MR_FALSE;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_clear(&store), -MR_EIO);

    /* Check automatic recovery write */
    mf.power_cut_enabled = MR_FALSE;
    mf.power_dead = MR_FALSE;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "b", "fresh", 5U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Check persistence after remount */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "b", buf, sizeof(buf)),
                          5);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "fresh", 5U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, try_write_and_gc_step) {
    mr_uint32_t i, prog_before, erase_before;
    mr_xstore_config_t config;
    char value[32], out[32];
    test_mock_flash_t mf;
    mr_xstore_t store;

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Skip an unused sector */
    prog_before = mf.program_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, 0U);

    /* Fill the active sector without switching */
    mr_memset(value, 0, sizeof(value));
    for (i = 0U; i < 3U; i++) {
        value[0] = (char)i;
        MR_TEST_ASSERT_EQ_INT(
            mr_xstore_try_write(&store, "x", value, sizeof(value)), 0);
    }
    prog_before = mf.program_calls;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_try_write(&store, "x", value, sizeof(value)), 0);
    value[0] = 3;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_try_write(&store, "x", value, sizeof(value)), -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, 0U);

    /* Switch to a free sector */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, 0U);
    for (i = 3U; i < 6U; i++) {
        value[0] = (char)i;
        MR_TEST_ASSERT_EQ_INT(
            mr_xstore_try_write(&store, "x", value, sizeof(value)), 0);
    }

    /* Reclaim the obsolete sector */
    erase_before = mf.erase_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, erase_before + 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, erase_before + 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "x", out, sizeof(out)),
                          (int)sizeof(out));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(value, out, sizeof(out)), 0);
    value[0] = 6;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_try_write(&store, "x", value, sizeof(value)), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, erase_before + 1U);
    MR_TEST_ASSERT_EQ_UINT(mf.lock_calls, mf.unlock_calls);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, gc_step_power_loss) {
    mr_uint32_t i, cuts, cut_op, prog_before, erase_before;
    test_mock_flash_t base_mf, mf;
    mr_xstore_config_t config;
    char value[32], out[32];
    mr_xstore_t store;

    /* Reset test state */
    mock_flash_reset(&base_mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &base_mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &base_mf),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "keep", "SAFE", 4U), 0);
    mr_memset(value, 0, sizeof(value));
    for (i = 0U; i < 3U; i++) {
        value[0] = (char)i;
        MR_TEST_ASSERT_EQ_INT(
            mr_xstore_try_write(&store, "x", value, sizeof(value)), 0);
    }

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Count mutation points in a successful move */
    mf = base_mf;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    mf.write_ops_seen = 0U;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, base_mf.erase_calls + 1U);
    cuts = mf.write_ops_seen;
    MR_TEST_ASSERT_GT_UINT(cuts, 1U);

    /* Skip a move with no append-space gain */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mf.write_ops_seen, cuts);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Cut power at each program or erase */
    for (cut_op = 1U; cut_op <= cuts; cut_op++) {
        mf = base_mf;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                              0);
        mf.write_ops_seen = 0U;
        mf.power_cut_enabled = MR_TRUE;
        mf.cut_at_op = cut_op;
        mf.partial_bytes = 4U;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), -MR_EIO);
        MR_TEST_ASSERT_EQ_INT(mf.power_dead, MR_TRUE);
        mf.power_cut_enabled = MR_FALSE;
        mf.power_dead = MR_FALSE;

        /* Defer recovery on the try-write path */
        erase_before = mf.erase_calls;
        prog_before = mf.program_calls;
        MR_TEST_ASSERT_EQ_INT(mr_xstore_try_write(&store, "keep", "NEW", 3U),
                              -MR_EAGAIN);
        MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_before);
        MR_TEST_ASSERT_EQ_UINT(mf.erase_calls, erase_before);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);

        /* Check the committed values after remount */
        MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf),
                              0);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "keep", out, sizeof(out)),
                              4);
        MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "SAFE", 4U), 0);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "x", out, sizeof(out)),
                              (int)sizeof(out));
        MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, value, sizeof(out)), 0);
        MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    }
}

MR_TEST(xstore, defaults_zero_wear_and_override) {
    static const mr_uint16_t def_port = 8080U;
    static const mr_xstore_default_t defs[] = {
        {
            .key = "net.ip",
            .val = "192.168.1.1",
            .len = 11U,
        },
        {
            .key = "net.port",
            .val = &def_port,
            .len = sizeof(def_port),
        },
    };
    mr_uint32_t prog_after_init;
    mr_xstore_config_t config;
    mr_uint16_t port_out;
    test_mock_flash_t mf;
    test_iter_ctx_t iter;
    mr_xstore_stat_t st;
    mr_xstore_t store;
    char buf[32];

    port_out = 0U;

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    config.defaults = defs;
    config.default_count = MR_ARRAY_SIZE(defs);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    prog_after_init = mf.program_calls;

    /* Read defaults without flash writes */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "net.ip"), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "net.ip", buf, sizeof(buf)), 11);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "192.168.1.1", 11U), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "net.port", &port_out, sizeof(port_out)),
        (int)sizeof(port_out));
    MR_TEST_ASSERT_EQ_UINT(port_out, 8080U);

    /* Skip unchanged default write */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "net.ip", "192.168.1.1", 11U),
                          0);
    MR_TEST_ASSERT_EQ_UINT(mf.program_calls, prog_after_init);

    /* Check default iteration and stat */
    mr_memset(&iter, 0, sizeof(iter));
    MR_TEST_ASSERT_EQ_INT(mr_xstore_foreach(&store, test_iter_cb, &iter), 0);
    MR_TEST_ASSERT_EQ_UINT(iter.count, 2U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_stat(&store, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.key_count, 2U);
    MR_TEST_ASSERT_EQ_UINT(st.used_bytes, 0U);

    /* Check override persistence */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "net.ip", "10.0.0.5", 8U), 0);
    MR_TEST_ASSERT_GT_UINT(mf.program_calls, prog_after_init);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "net.ip", buf, sizeof(buf)), 8);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "10.0.0.5", 8U), 0);

    /* Check default fallback */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "net.ip"), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "net.ip", buf, sizeof(buf)), 11);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(buf, "192.168.1.1", 11U), 0);

    /* Restore defaults by clear */
    port_out = 9090U;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "net.port", &port_out, sizeof(port_out)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_clear(&store), 0);
    port_out = 0U;
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "net.port", &port_out, sizeof(port_out)),
        (int)sizeof(port_out));
    MR_TEST_ASSERT_EQ_UINT(port_out, 8080U);

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, ram_cache_o1_lookup_and_overflow_fallback) {
    mr_xstore_config_t config;
    test_mock_flash_t mf;
    mr_xstore_t store;
    mr_uint32_t val;
    mr_uint32_t i;
    char key[16];

    val = 0U;

#if (MR_CFG_XSTORE_CACHE_SIZE >= 20U)
    mr_uint32_t reads_before;
#endif /* (MR_CFG_XSTORE_CACHE_SIZE >= 20U) */

    /* 8 sectors x 512B = 4096B */
    mock_flash_reset(&mf, 512U, 8U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 4096ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Fill 20 cache entries */
    for (i = 0U; i < 20U; i++) {
        mr_sprintf(key, "k.%u", (unsigned)i);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, key, &i, sizeof(i)), 0);
    }

#if (MR_CFG_XSTORE_CACHE_SIZE >= 20U)
    /* Check cached miss */
    reads_before = mf.read_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "does.not.exist"), MR_FALSE);
    MR_TEST_ASSERT_EQ_UINT(mf.read_calls, reads_before);

    /* Check cached hit */
    reads_before = mf.read_calls;
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "k.0", &val, sizeof(val)),
                          (int)sizeof(val));
    MR_TEST_ASSERT_EQ_UINT(val, 0U);
    MR_TEST_ASSERT_LE_UINT(mf.read_calls - reads_before, 3U);
#endif /* (MR_CFG_XSTORE_CACHE_SIZE >= 20U) */

    /* Check cache overflow fallback */
    for (i = 20U; i < 42U; i++) {
        mr_sprintf(key, "k.%u", (unsigned)i);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, key, &i, sizeof(i)), 0);
    }

    /* Check cache overflow remount */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    for (i = 0U; i < 42U; i++) {
        mr_sprintf(key, "k.%u", (unsigned)i);
        MR_TEST_ASSERT_EQ_INT(
            (int)mr_xstore_read(&store, key, &val, sizeof(val)),
            (int)sizeof(val));
        MR_TEST_ASSERT_EQ_UINT(val, i);
    }
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, gc_cross_sector_pack_and_stall_guard) {
    mr_uint8_t val_a[48], val_b[48], val_big[80], out[80];
    mr_xstore_config_t config;
    mr_uint32_t erase_before;
    test_mock_flash_t mf;
    mr_xstore_t store;

    /* Init test data */
    mr_memset(val_a, 0x11, sizeof(val_a));
    mr_memset(val_b, 0x22, sizeof(val_b));
    mr_memset(val_big, 0x33, sizeof(val_big));

    /* 3 sectors x 256B, prog 8B (max_usable = 216B).
     * Fill Sector 0 with k0(72B) + k1(72B) + tm(48B) = 192B (24B left).
     * Removing tm puts delete(24B) in Sector 1, then k2(72B) + k3(48B) = 144B
     * (72B left in Sector 1). Writing big(104B) requires packing k0 from
     * Sector 0 into Sector 1 and moving k1 to Sector 2.
     */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Write XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k0", val_a, 48U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k1", val_b, 48U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "tm", val_a, 24U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_remove(&store, "tm"), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k2", val_a, 48U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "k3", val_b, 24U), 0);

    /* Pack across sectors to fit 104B record */
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "big", val_big, sizeof(val_big)), 0);

    /* Verify all keys survive remount */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "k0", out, sizeof(out)),
                          48);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, val_a, 48U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "k1", out, sizeof(out)),
                          48);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, val_b, 48U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "k2", out, sizeof(out)),
                          48);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, val_a, 48U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "k3", out, sizeof(out)),
                          24);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, val_b, 24U), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "big", out, sizeof(out)),
                          (int)sizeof(val_big));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, val_big, sizeof(val_big)), 0);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Verify stall guard stops without spinning on unmergeable sectors:
     * S0: one 120B record (96B val), S1: one 120B record (96B val).
     * Total live = 240B, total usable = 432B, free = 192B.
     * Writing a 104B record (80B val) cannot fit in either sector because
     * 120B + 120B > 216B and 120B + 24B(gc_done) + 104B > 216B.
     */
    mock_flash_reset(&mf, 256U, 3U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 768ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    {
        mr_uint8_t mid[96];
        mr_memset(mid, 0x55, sizeof(mid));
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "m0", mid, sizeof(mid)),
                              0);
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "m1", mid, sizeof(mid)),
                              0);
    }
    erase_before = mf.erase_calls;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "big", val_big, sizeof(val_big)), -MR_ENOMEM);
    MR_TEST_ASSERT_LE_UINT(mf.erase_calls - erase_before, 2U);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, corrupt_payload_preserves_following_records) {
    mr_xstore_config_t config;
    test_mock_flash_t mf;
    test_iter_ctx_t iter;
    mr_xstore_stat_t st;
    mr_xstore_t store;
    mr_uint32_t i;
    char out[16];

    /* 2 sectors x 256B, prog 8B: sec_hdr = 16B */
    mock_flash_reset(&mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Write A then B in sector 0 */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "alpha", "AAAA", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "beta", "BBBB", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Confirm normal remount reads B */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "beta", out, sizeof(out)),
                          4);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "BBBB", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Flip 1 bit in A's payload (sec_hdr=16, rec_hdr=12, key="alpha"=5) */
    mf.mem[16U + 12U + 5U] ^= 0x01U;

    /* Remount: A is corrupt (-MR_ENOENT), B remains readable/enumerable */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "alpha", out, sizeof(out)), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "beta", out, sizeof(out)),
                          4);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "BBBB", 4U), 0);

    /* Init test data */
    mr_memset(&iter, 0, sizeof(iter));
    MR_TEST_ASSERT_EQ_INT(mr_xstore_foreach(&store, test_iter_cb, &iter), 0);
    MR_TEST_ASSERT_EQ_UINT(iter.count, 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_stat(&store, &st), 0);
    MR_TEST_ASSERT_EQ_UINT(st.key_count, 1U);

    /* Force GC across sectors and verify B is rescued */
    for (i = 0U; i < 6U; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "cnt", &i, sizeof(i)), 0);
    }
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Read XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "alpha", out, sizeof(out)), -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "beta", out, sizeof(out)),
                          4);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "BBBB", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, cached_read_detects_runtime_bit_flip) {
    static const mr_uint8_t relay_val[6]
        = {0xE1U, 0x02U, 0x03U, 0x04U, 0x05U, 0x06U};
    mr_xstore_config_t config;
    mr_uint32_t second_off;
    test_mock_flash_t mf;
    mr_uint8_t out[16];
    mr_xstore_t store;

    /* 2 sectors x 256B, prog 8B: sec_hdr = 16B */
    mock_flash_reset(&mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* Write 6-byte relay.count (sec_hdr=16, rec_hdr=12, key=11) */
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "relay.count", relay_val, sizeof(relay_val)),
        0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "relay.count", out, sizeof(out)), 6);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, relay_val, sizeof(relay_val)), 0);

    /* Flip first value byte 0xE1 -> 0xE0 without remounting */
    mf.mem[16U + 12U + 11U] ^= 0x01U;
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "relay.count", out, sizeof(out)),
        -MR_ENOENT);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_exists(&store, "relay.count"), MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Verify fallback to intact older version when latest cached record flips */
    mock_flash_reset(&mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "ver", "OLD1", 4U), 0);
    second_off = store.active_off;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "ver", "NEW2", 4U), 0);

    /* Flip 1 bit in "NEW2" value without remounting */
    mf.mem[second_off + 12U + 3U] ^= 0x01U;
    /* Fail the first sector header read during the fallback scan */
    mf.fail_read_at_partition_start = MR_TRUE;
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "ver", out, sizeof(out)),
                          -MR_EIO);
    MR_TEST_ASSERT_EQ_INT(mf.fail_read_at_partition_start, MR_FALSE);

    /* Retry must still scan and find the older value */
    MR_TEST_ASSERT_EQ_INT((int)mr_xstore_read(&store, "ver", out, sizeof(out)),
                          4);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "OLD1", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mf.strict_ecc_violated, MR_FALSE);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

MR_TEST(xstore, cached_lookup_distinguishes_corruption_from_collision) {
    mr_xstore_config_t config;
    mr_uint32_t newest_off;
    test_mock_flash_t mf;
    mr_xstore_t store;
    char out[4];

    /* Reset test state */
    mock_flash_reset(&mf, 256U, 2U, 8U, 0xFFU);
    make_config(&config, &mf, 0ULL, 512ULL);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);

    /* These keys have the same FNV-1a hash but different lengths. */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "costarring", "peer", 4U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "liquid", "old", 3U), 0);
    newest_off = store.active_off;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "liquid", "new", 3U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "liquid", out, sizeof(out)),
                          3);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "new", 3U), 0);
#if (MR_CFG_XSTORE_CACHE_SIZE >= 2U)
    /* Check cached lookup distinguishes */
    MR_TEST_ASSERT_EQ_INT(store.cache_complete, MR_TRUE);
#endif /* (MR_CFG_XSTORE_CACHE_SIZE >= 2U) */

    /* Flip a key byte without changing the record boundary. */
    mf.mem[newest_off + 12U] ^= 0x01U;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "liquid", out, sizeof(out)),
                          3);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "old", 3U), 0);
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_read(&store, "costarring", out, sizeof(out)), 4);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "peer", 4U), 0);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Init XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_ops, &mf), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_read(&store, "liquid", out, sizeof(out)),
                          3);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(out, "old", 3U), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}

#if defined(MR_USE_MODULE_XSTORE_NAND)
/* Sequential NAND mock */

#define TEST_NAND_PAGE_SIZE             (2048U)
#define TEST_NAND_BLOCK_SIZE            (16384U) /* 8 pages / block */
#define TEST_NAND_BLOCK_COUNT           (3U)
#define TEST_NAND_TOTAL_SIZE                                                   \
    (TEST_NAND_BLOCK_SIZE * TEST_NAND_BLOCK_COUNT)

typedef struct test_mock_nand {
    mr_uint8_t mem[TEST_NAND_TOTAL_SIZE];
    mr_uint32_t next_page_in_blk[TEST_NAND_BLOCK_COUNT];
    mr_uint32_t erase_cnt[TEST_NAND_BLOCK_COUNT];
    mr_uint32_t program_calls;
    mr_bool_t nand_rule_violated;

    mr_bool_t power_cut_enabled;
    mr_uint32_t write_ops_seen;
    mr_uint32_t cut_at_op;
    mr_bool_t power_dead;
} test_mock_nand_t;

static void mock_nand_reset(test_mock_nand_t *mn) {
    mr_memset(mn, 0, sizeof(*mn));
    mr_memset(mn->mem, 0xFF, sizeof(mn->mem));
}

static mr_ssize_t nand_read(void *priv, mr_uint64_t offset, void *buf,
                            mr_size_t size) {
    test_mock_nand_t *mn;

    mn = (test_mock_nand_t *)priv;

    if ((offset > TEST_NAND_TOTAL_SIZE)
        || (size > (TEST_NAND_TOTAL_SIZE - offset))) {
        return -MR_EINVAL;
    }
    mr_memcpy(buf, &mn->mem[offset], size);
    return (mr_ssize_t)size;
}

static mr_ssize_t nand_program(void *priv, mr_uint64_t offset, const void *buf,
                               mr_size_t size) {
    test_mock_nand_t *mn;
    mr_uint32_t page;
    mr_uint32_t blk;

    mn = (test_mock_nand_t *)priv;

    if (mn->power_dead == MR_TRUE) {
        return -MR_EIO;
    }
    /* Check 2KB page alignment */
    if ((size != TEST_NAND_PAGE_SIZE)
        || ((offset % TEST_NAND_PAGE_SIZE) != 0ULL)
        || (offset >= TEST_NAND_TOTAL_SIZE)) {
        mn->nand_rule_violated = MR_TRUE;
        return -MR_EINVAL;
    }

    blk = (mr_uint32_t)(offset / TEST_NAND_BLOCK_SIZE);
    page = (mr_uint32_t)((offset % TEST_NAND_BLOCK_SIZE) / TEST_NAND_PAGE_SIZE);

    /* Check NAND program order */
    if (page != mn->next_page_in_blk[blk]) {
        mn->nand_rule_violated = MR_TRUE;
        return -MR_EIO;
    }

    mn->program_calls++;
    mn->write_ops_seen++;
    if ((mn->power_cut_enabled == MR_TRUE)
        && (mn->write_ops_seen >= mn->cut_at_op)) {
        /* Simulate torn half-page program */
        mr_memcpy(&mn->mem[offset], buf, TEST_NAND_PAGE_SIZE / 2U);
        mn->next_page_in_blk[blk] = page + 1U;
        mn->power_dead = MR_TRUE;
        return -MR_EIO;
    }

    mr_memcpy(&mn->mem[offset], buf, size);
    mn->next_page_in_blk[blk] = page + 1U;
    return (mr_ssize_t)size;
}

static mr_err_t nand_erase(void *priv, mr_uint64_t offset, mr_uint64_t size) {
    test_mock_nand_t *mn;
    mr_uint32_t blk;

    mn = (test_mock_nand_t *)priv;

    if (mn->power_dead == MR_TRUE) {
        return -MR_EIO;
    }
    if ((size != TEST_NAND_BLOCK_SIZE)
        || ((offset % TEST_NAND_BLOCK_SIZE) != 0ULL)
        || (offset >= TEST_NAND_TOTAL_SIZE)) {
        mn->nand_rule_violated = MR_TRUE;
        return -MR_EINVAL;
    }

    mn->write_ops_seen++;
    if ((mn->power_cut_enabled == MR_TRUE)
        && (mn->write_ops_seen >= mn->cut_at_op)) {
        mr_memset(&mn->mem[offset], 0x55, 64U);
        mn->power_dead = MR_TRUE;
        return -MR_EIO;
    }

    blk = (mr_uint32_t)(offset / TEST_NAND_BLOCK_SIZE);
    mr_memset(&mn->mem[offset], 0xFF, (mr_size_t)size);
    mn->next_page_in_blk[blk] = 0U;
    mn->erase_cnt[blk]++;
    return 0;
}

static const mr_xstore_ops_t mock_nand_ops = {
    .read = nand_read,
    .program = nand_program,
    .erase = nand_erase,
    .lock = MR_NULL,
    .unlock = MR_NULL,
};

MR_TEST(xstore, nand_2kb_nop1_multipage_gc_and_power_loss) {
    static mr_uint8_t big_out[3000];
    static mr_uint8_t big_in[3000];
    static test_mock_nand_t mn;
    static mr_xstore_t store;
    mr_xstore_config_t config;
    mr_uint32_t prog_before;
    char small_out[16];
    mr_uint32_t i;

    /* Reset test state */
    mock_nand_reset(&mn);
    mr_memset(&config, 0, sizeof(config));
    config.offset = 0ULL;
    config.size = TEST_NAND_TOTAL_SIZE;
    config.sector_size = TEST_NAND_BLOCK_SIZE;
    config.program_size = TEST_NAND_PAGE_SIZE;
    mr_memset(config.erased_value, 0xFF, 4U);

    /* Init XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_nand_ops, &mn),
                          0);

    /* Check small record (one page) */
    prog_before = mn.program_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "sn", "NAND-01", 7U), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.program_calls - prog_before, 1U);

    /* Check exact 2048-byte page fit */
    for (i = 0U; i < sizeof(big_in); i++) {
        big_in[i] = (mr_uint8_t)((i * 17U + 3U) & 0xFFU);
    }
    prog_before = mn.program_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "b1p0", big_in, 2024U), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.program_calls - prog_before, 1U);

    /* Check one-byte page overflow */
    prog_before = mn.program_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "b2p0", big_in, 2025U), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.program_calls - prog_before, 2U);

    /* Check multi-page record */
    prog_before = mn.program_calls;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "blob", big_in, sizeof(big_in)), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.program_calls - prog_before, 2U);

    /* Force multi-block GC */
    for (i = 0U; i < 20U; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "cnt", &i, sizeof(i)), 0);
    }

    /* Remount and verify all records */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_nand_ops, &mn),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "sn", small_out, sizeof(small_out)), 7);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(small_out, "NAND-01", 7U), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "b1p0", big_out, sizeof(big_out)), 2024);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(big_out, big_in, 2024U), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "b2p0", big_out, sizeof(big_out)), 2025);
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(big_out, big_in, 2025U), 0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "blob", big_out, sizeof(big_out)),
        (int)sizeof(big_in));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(big_out, big_in, sizeof(big_in)), 0);

    /* Inject multi-page power cut */
    mn.write_ops_seen = 0U;
    mn.power_cut_enabled = MR_TRUE;
    mn.cut_at_op = 1U;
    mn.power_dead = MR_FALSE;
    big_in[0] ^= 0xFFU;
    MR_TEST_ASSERT_EQ_INT(
        mr_xstore_write(&store, "blob", big_in, sizeof(big_in)), -MR_EIO);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Check recovered value and write */
    mn.power_cut_enabled = MR_FALSE;
    mn.power_dead = MR_FALSE;
    big_in[0] ^= 0xFFU;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_nand_ops, &mn),
                          0);
    MR_TEST_ASSERT_EQ_INT(
        (int)mr_xstore_read(&store, "blob", big_out, sizeof(big_out)),
        (int)sizeof(big_in));
    MR_TEST_ASSERT_EQ_INT(mr_memcmp(big_out, big_in, sizeof(big_in)), 0);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_write(&store, "post", "OK", 2U), 0);
    MR_TEST_ASSERT_EQ_INT(mn.nand_rule_violated, MR_FALSE);

    /* Delete XStore */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);

    /* Reclaim a full NAND block explicitly */
    mock_nand_reset(&mn);
    config.size = 2ULL * TEST_NAND_BLOCK_SIZE;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_init(&store, &config, &mock_nand_ops, &mn),
                          0);
    for (i = 0U; i < (TEST_NAND_BLOCK_SIZE / TEST_NAND_PAGE_SIZE) - 2U; i++) {
        MR_TEST_ASSERT_EQ_INT(mr_xstore_try_write(&store, "cnt", &i, sizeof(i)),
                              0);
    }
    prog_before = mn.program_calls;
    MR_TEST_ASSERT_EQ_INT(mr_xstore_try_write(&store, "cnt", &i, sizeof(i)),
                          -MR_EAGAIN);
    MR_TEST_ASSERT_EQ_UINT(mn.program_calls, prog_before);
    MR_TEST_ASSERT_EQ_UINT(mn.erase_cnt[0], 0U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_gc_step(&store), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.erase_cnt[0], 1U);
    MR_TEST_ASSERT_EQ_INT(mr_xstore_try_write(&store, "cnt", &i, sizeof(i)), 0);
    MR_TEST_ASSERT_EQ_UINT(mn.erase_cnt[1], 0U);
    MR_TEST_ASSERT_EQ_INT(mn.nand_rule_violated, MR_FALSE);

    /* Delete XStore instance */
    MR_TEST_ASSERT_EQ_INT(mr_xstore_del(&store), 0);
}
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */
#endif /* defined(MR_USE_TEST) && defined(MR_USE_MODULE_XSTORE) */
