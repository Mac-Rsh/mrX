/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/modules/xboot/mr_xboot.h>
#if defined(MR_USE_MODULE_XBOOT)
#include <mrX/libc/mr_string.h>
#include <setjmp.h>
#include <stddef.h>

#define TEST_XBOOT_PRODUCT_ID           (0x58585858U)
#define TEST_XBOOT_SLOT_SIZE            (512U)
#define TEST_XBOOT_STATE_SIZE           (256U)
#define TEST_XBOOT_SLOT_A               (0U)
#define TEST_XBOOT_SLOT_B               (TEST_XBOOT_SLOT_SIZE)
#define TEST_XBOOT_RECOVERY             (TEST_XBOOT_SLOT_SIZE * 2U)
#define TEST_XBOOT_STATE_A              (TEST_XBOOT_SLOT_SIZE * 3U)
#define TEST_XBOOT_STATE_B              (TEST_XBOOT_STATE_A + TEST_XBOOT_STATE_SIZE)
#define TEST_XBOOT_STORAGE_SIZE         (TEST_XBOOT_STATE_B + TEST_XBOOT_STATE_SIZE)
#define TEST_XBOOT_SN_SIZE              (8U)
#define TEST_XBOOT_SIGNATURE            (0xA5U)

typedef struct test_xboot_store {
    mr_uint8_t image[TEST_XBOOT_STORAGE_SIZE];
    mr_xboot_source_t source;
    mr_uint32_t rollback;
    mr_err_t read_error;
    mr_bool_t read_fault;
    mr_uint64_t read_fault_offset;
    mr_err_t read_fault_error;
    mr_int64_t read_short;
    mr_err_t program_error;
    mr_bool_t program_fault;
    mr_uint64_t program_fault_offset;
    mr_err_t program_fault_error;
    mr_int64_t program_short;
    mr_uint32_t program_calls;
    mr_err_t erase_error;
    mr_uint32_t erase_fail_at;
    mr_uint32_t erase_calls;
    mr_err_t rollback_read_error;
    mr_err_t rollback_update_error;
    mr_uint32_t rollback_updates;
    mr_uint32_t jump_fail_left;
    mr_uint64_t jump_offset;
    mr_uint32_t jump_calls;
    jmp_buf xboot_env;
    mr_bool_t xboot_armed;
    mr_bool_t corrupt_program;
    jmp_buf reset_env;
    mr_bool_t reset_armed;
    mr_uint64_t reset_offset;
    mr_uint8_t hash_acc;
    mr_size_t hash_len;
    mr_uint32_t hash_begins;
    mr_uint32_t hash_bytes;
    mr_err_t hash_error;
    mr_uint32_t verify_calls;
    mr_err_t verify_error;
    mr_err_t auth_error;
    mr_uint8_t sn[TEST_XBOOT_SN_SIZE];
    mr_size_t sn_size;
    mr_ssize_t sn_error;
} test_xboot_store_t;

static const mr_uint8_t test_xboot_payload[] = {
    0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80,
};

static void test_xboot_store_reset(test_xboot_store_t *store) {
    /* Blank storage is erased, not zero */
    mr_memset(store, 0, sizeof(*store));
    mr_memset(store->image, 0xFF, sizeof(store->image));
    store->read_short = -1;
    store->program_short = -1;
}

static mr_bool_t test_xboot_contains(mr_uint64_t offset, mr_uint64_t size) {
    if ((size == 0U) || (size > TEST_XBOOT_STORAGE_SIZE)) {
        return MR_FALSE;
    }
    return (offset <= (TEST_XBOOT_STORAGE_SIZE - size));
}

static mr_int64_t test_xboot_read(mr_xboot_t *xboot, mr_uint64_t offset,
                                  void *data, mr_uint64_t size) {
    test_xboot_store_t *store;

    /* Inject read failures */
    store = xboot->priv;
    if (store->read_error != 0) {
        return store->read_error;
    }
    if (store->read_fault && (offset == store->read_fault_offset)) {
        return store->read_fault_error;
    }
    if (!test_xboot_contains(offset, size)) {
        return -MR_EINVAL;
    }
    if ((store->read_short >= 0) && ((mr_uint64_t)store->read_short < size)) {
        size = (mr_uint64_t)store->read_short;
    }
    mr_memcpy(data, &store->image[(mr_size_t)offset], (mr_size_t)size);
    return (mr_int64_t)size;
}

static mr_int64_t test_xboot_program(mr_xboot_t *xboot, mr_uint64_t offset,
                                     const void *data, mr_uint64_t size) {
    test_xboot_store_t *store;

    /* Inject program failures */
    store = xboot->priv;
    store->program_calls++;
    if (store->program_error != 0) {
        return store->program_error;
    }
    if (store->program_fault && (offset == store->program_fault_offset)) {
        return store->program_fault_error;
    }
    if (!test_xboot_contains(offset, size)) {
        return -MR_EINVAL;
    }
    if ((store->program_short >= 0)
        && ((mr_uint64_t)store->program_short < size)) {
        size = (mr_uint64_t)store->program_short;
    }
    mr_memcpy(&store->image[(mr_size_t)offset], data, (mr_size_t)size);
    if (store->corrupt_program && (size != 0U)) {
        store->image[(mr_size_t)offset] ^= 0x01U;
    }
    if (store->reset_armed && (offset == store->reset_offset)) {
        store->reset_armed = MR_FALSE;
        longjmp(store->reset_env, 1);
    }
    return (mr_int64_t)size;
}

static mr_err_t test_xboot_erase(mr_xboot_t *xboot, mr_uint64_t offset,
                                 mr_uint64_t size) {
    test_xboot_store_t *store;

    /* Inject erase failures before touching storage */
    store = xboot->priv;
    store->erase_calls++;
    if (store->erase_error != 0) {
        return store->erase_error;
    }
    if ((store->erase_fail_at != 0U)
        && (store->erase_calls == store->erase_fail_at)) {
        return -MR_EIO;
    }
    if (!test_xboot_contains(offset, size)) {
        return -MR_EINVAL;
    }
    mr_memset(&store->image[(mr_size_t)offset], 0xFF, (mr_size_t)size);
    return 0;
}

static mr_ssize_t test_xboot_sn_read(mr_xboot_t *xboot, void *data,
                                     mr_size_t size) {
    test_xboot_store_t *store;
    mr_size_t count;

    /* Read the stored serial number */
    store = xboot->priv;
    if (store->sn_error != 0) {
        return store->sn_error;
    }
    count = store->sn_size;
    if (count > size) {
        count = size;
    }
    mr_memcpy(data, store->sn, count);
    return (mr_ssize_t)count;
}

static mr_ssize_t test_xboot_sn_write(mr_xboot_t *xboot, const void *data,
                                      mr_size_t size) {
    test_xboot_store_t *store;

    /* Replace the stored serial number */
    store = xboot->priv;
    if (store->sn_error != 0) {
        return store->sn_error;
    }
    if (size > sizeof(store->sn)) {
        return -MR_ERANGE;
    }
    mr_memcpy(store->sn, data, size);
    store->sn_size = size;
    return (mr_ssize_t)size;
}

static mr_xboot_source_t test_xboot_source(mr_xboot_t *xboot) {
    test_xboot_store_t *store;

    store = xboot->priv;
    return store->source;
}

static mr_err_t test_xboot_rollback_read(mr_xboot_t *xboot,
                                         mr_uint32_t *version) {
    test_xboot_store_t *store;

    store = xboot->priv;
    if (store->rollback_read_error != 0) {
        return store->rollback_read_error;
    }
    *version = store->rollback;
    return 0;
}

static mr_err_t test_xboot_rollback_update(mr_xboot_t *xboot,
                                           mr_uint32_t version) {
    test_xboot_store_t *store;

    store = xboot->priv;
    store->rollback_updates++;
    if (store->rollback_update_error != 0) {
        return store->rollback_update_error;
    }
    store->rollback = version;
    return 0;
}

static mr_err_t test_xboot_jump(mr_xboot_t *xboot, mr_uint64_t offset) {
    test_xboot_store_t *store;

    /* A returning jump is a failed boot; success leaves mr_xboot_start */
    store = xboot->priv;
    store->jump_calls++;
    store->jump_offset = offset;
    if (store->jump_fail_left != 0U) {
        store->jump_fail_left--;
        return -MR_EIO;
    }
    if (store->xboot_armed) {
        store->xboot_armed = MR_FALSE;
        longjmp(store->xboot_env, 1);
    }
    return -MR_EIO;
}

static void test_xboot_digest(const void *data, mr_size_t size,
                              mr_uint8_t digest[MR_XBOOT_SHA256_SIZE]) {
    const mr_uint8_t *bytes;
    mr_uint8_t acc;
    mr_size_t i;

    bytes = data;
    mr_memset(digest, 0, MR_XBOOT_SHA256_SIZE);
    acc = 0U;
    for (i = 0U; i < size; i++) {
        acc = (mr_uint8_t)(acc ^ bytes[i]);
    }
    digest[0] = acc;
    digest[1] = (mr_uint8_t)size;
    digest[2] = (mr_uint8_t)(size >> 8);
}

static void test_xboot_auth_tag(const void *data, mr_size_t size,
                                mr_uint8_t tag[MR_XBOOT_SHA256_SIZE]) {
    const mr_uint8_t *bytes;
    mr_size_t i;

    bytes = data;
    mr_memset(tag, 0, MR_XBOOT_SHA256_SIZE);
    tag[0] = 0x5CU;
    for (i = 0U; i < size; i++) {
        tag[0] = (mr_uint8_t)(tag[0] ^ bytes[i]);
        tag[1] = (mr_uint8_t)(tag[1] + bytes[i]);
    }
}

#if defined(MR_USE_MODULE_XBOOT_SHA256)
static mr_err_t test_xboot_hash_begin(mr_xboot_t *xboot) {
    test_xboot_store_t *store;

    store = xboot->priv;
    if (store->hash_error != 0) {
        return store->hash_error;
    }
    store->hash_begins++;
    store->hash_acc = 0U;
    store->hash_len = 0U;
    return 0;
}

static mr_err_t test_xboot_hash_update(mr_xboot_t *xboot, const void *data,
                                       mr_size_t size) {
    test_xboot_store_t *store;
    const mr_uint8_t *bytes;
    mr_size_t i;

    store = xboot->priv;
    bytes = data;
    if (store->hash_error != 0) {
        return store->hash_error;
    }
    for (i = 0U; i < size; i++) {
        store->hash_acc = (mr_uint8_t)(store->hash_acc ^ bytes[i]);
    }
    store->hash_len += size;
    store->hash_bytes += (mr_uint32_t)size;
    return 0;
}

static mr_err_t test_xboot_hash_end(mr_xboot_t *xboot,
                                    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE]) {
    test_xboot_store_t *store;

    store = xboot->priv;
    if (store->hash_error != 0) {
        return store->hash_error;
    }
    mr_memset(digest, 0, MR_XBOOT_SHA256_SIZE);
    digest[0] = store->hash_acc;
    digest[1] = (mr_uint8_t)store->hash_len;
    digest[2] = (mr_uint8_t)(store->hash_len >> 8);
    return 0;
}
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
static void test_xboot_sign_manifest(mr_xboot_manifest_t *manifest) {
    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE];

    test_xboot_digest(manifest, sizeof(*manifest) - sizeof(manifest->signature),
                      digest);
    manifest->signature[0] = TEST_XBOOT_SIGNATURE;
    manifest->signature[1] = digest[0];
    manifest->signature[2] = digest[1];
    manifest->signature[3] = digest[2];
}

static mr_err_t
    test_xboot_verify(mr_xboot_t *xboot, mr_uint8_t key_id,
                      const mr_uint8_t digest[MR_XBOOT_SHA256_SIZE],
                      const mr_uint8_t signature[MR_XBOOT_ECDSA_P256_SIZE]) {
    test_xboot_store_t *store;

    store = xboot->priv;
    store->verify_calls++;
    if (store->verify_error != 0) {
        return store->verify_error;
    }
    if ((key_id != 1U) || (signature[0] != TEST_XBOOT_SIGNATURE)
        || (signature[1] != digest[0]) || (signature[2] != digest[1])
        || (signature[3] != digest[2])) {
        return -MR_EINVAL;
    }
    return 0;
}
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */

#if defined(MR_USE_MODULE_XBOOT_AUTH)
static mr_err_t test_xboot_auth(mr_xboot_t *xboot, const void *data,
                                mr_size_t size,
                                mr_uint8_t auth[MR_XBOOT_SHA256_SIZE]) {
    test_xboot_store_t *store;

    store = xboot->priv;
    if (store->auth_error != 0) {
        return store->auth_error;
    }
    test_xboot_auth_tag(data, size, auth);
    return 0;
}
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

static void test_xboot_ops_init(mr_xboot_ops_t *ops) {
    /* Host storage has no hardware rollback counter */
    ops->read = test_xboot_read;
    ops->program = test_xboot_program;
    ops->erase = test_xboot_erase;
    ops->sn_read = test_xboot_sn_read;
    ops->sn_write = test_xboot_sn_write;
    ops->source = test_xboot_source;
    ops->rollback_read = MR_NULL;
    ops->rollback_update = MR_NULL;
    ops->jump = test_xboot_jump;
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    ops->hash_begin = test_xboot_hash_begin;
    ops->hash_update = test_xboot_hash_update;
    ops->hash_end = test_xboot_hash_end;
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    ops->verify = test_xboot_verify;
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    ops->auth = test_xboot_auth;
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
}

static void test_xboot_config_set(mr_xboot_config_t *config) {
    mr_memset(config, 0, sizeof(*config));
    config->product_id = TEST_XBOOT_PRODUCT_ID;
    config->slot_a_offset = TEST_XBOOT_SLOT_A;
    config->slot_a_size = TEST_XBOOT_SLOT_SIZE;
    config->slot_b_offset = TEST_XBOOT_SLOT_B;
    config->slot_b_size = TEST_XBOOT_SLOT_SIZE;
    config->state_a_offset = TEST_XBOOT_STATE_A;
    config->state_b_offset = TEST_XBOOT_STATE_B;
    config->state_size = TEST_XBOOT_STATE_SIZE;
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    config->recovery_offset = TEST_XBOOT_RECOVERY;
    config->recovery_size = TEST_XBOOT_SLOT_SIZE;
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
}

static mr_err_t test_xboot_open_config(mr_xboot_t *xboot,
                                       test_xboot_store_t *store,
                                       const mr_xboot_ops_t *ops,
                                       const mr_xboot_config_t *config) {
    mr_memset(xboot, 0, sizeof(*xboot));
    return mr_xboot_init(xboot, config, ops, store);
}

static mr_err_t test_xboot_open(mr_xboot_t *xboot, test_xboot_store_t *store,
                                const mr_xboot_ops_t *ops) {
    mr_xboot_config_t config;

    test_xboot_config_set(&config);
    return test_xboot_open_config(xboot, store, ops, &config);
}

static void test_xboot_close(mr_xboot_t *xboot, mr_err_t ret) {
    if (ret == 0) {
        mr_xboot_del(xboot);
    }
}

static mr_err_t test_xboot_boot(mr_xboot_t *xboot) {
    test_xboot_store_t *store;
    mr_err_t ret;

    /* Success never returns from jump */
    store = xboot->priv;
    if (setjmp(store->xboot_env) != 0) {
        return 0;
    }
    store->xboot_armed = MR_TRUE;
    ret = mr_xboot_start(xboot);
    store->xboot_armed = MR_FALSE;
    return ret;
}

static void test_xboot_manifest_set(mr_xboot_manifest_t *manifest,
                                    mr_uint32_t product_id,
                                    mr_uint32_t security,
                                    mr_uint64_t image_size) {
    mr_memset(manifest, 0, sizeof(*manifest));
    manifest->product_id = product_id;
    manifest->firmware_version = 3U;
    manifest->security_version = security;
    manifest->image_size = image_size;
    manifest->key_id = 1U;
}

static void test_xboot_seal(mr_xboot_manifest_t *manifest, const void *image,
                            mr_size_t size) {
    manifest->image_size = size;
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    test_xboot_digest(image, size, manifest->image_hash);
#else
    (void)image;
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    test_xboot_sign_manifest(manifest);
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
}

static void test_xboot_plant_image(test_xboot_store_t *store, mr_size_t offset,
                                   mr_uint32_t product_id, mr_uint32_t security,
                                   mr_uint64_t image_size) {
    mr_xboot_manifest_t manifest;
    mr_size_t count;

    test_xboot_manifest_set(&manifest, product_id, security, image_size);
    count = sizeof(test_xboot_payload);
    if ((mr_uint64_t)count > image_size) {
        count = (mr_size_t)image_size;
    }
    if ((count != 0U) && (image_size == (mr_uint64_t)count)) {
        test_xboot_seal(&manifest, test_xboot_payload, count);
    }
    mr_memcpy(&store->image[offset], &manifest, sizeof(manifest));
    if (count != 0U) {
        mr_memcpy(&store->image[offset + sizeof(manifest)], test_xboot_payload,
                  count);
    }
}

static void test_xboot_load_state(const test_xboot_store_t *store,
                                  mr_size_t offset, mr_xboot_state_t *state) {
    mr_memcpy(state, &store->image[offset], sizeof(*state));
}

static void test_xboot_expect_image(volatile mr_uint32_t *__test_status,
                                    const test_xboot_store_t *store,
                                    mr_size_t offset, mr_uint32_t security) {
    mr_xboot_manifest_t manifest;

    mr_memcpy(&manifest, &store->image[offset], sizeof(manifest));
    MR_TEST_EXPECT_EQ_UINT(manifest.product_id, TEST_XBOOT_PRODUCT_ID);
    MR_TEST_EXPECT_EQ_UINT(manifest.firmware_version, 3U);
    MR_TEST_EXPECT_EQ_UINT(manifest.security_version, security);
    MR_TEST_EXPECT_EQ_UINT(manifest.image_size, sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_UINT(manifest.key_id, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(&store->image[offset + sizeof(manifest)],
                                    test_xboot_payload,
                                    sizeof(test_xboot_payload)),
                          0);
}

static void test_xboot_expect_blank(volatile mr_uint32_t *__test_status,
                                    const test_xboot_store_t *store,
                                    mr_size_t offset) {
    MR_TEST_EXPECT_EQ_UINT(store->image[offset], 0xFFU);
}

MR_TEST(xboot, config_range) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_config_t config;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_config_set(&config);

    /* Slot and state must hold their records */
    config.slot_a_size = sizeof(mr_xboot_manifest_t) - 1U;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_ERANGE);
    test_xboot_close(&xboot, ret);

    /* Set XBoot config */
    test_xboot_config_set(&config);
    config.state_size = sizeof(mr_xboot_state_t) - 1U;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_ERANGE);
    test_xboot_close(&xboot, ret);

    /* A region may end on the last byte, but not past it */
    test_xboot_config_set(&config);
    config.slot_a_offset = MR_UINT64_MAX - TEST_XBOOT_SLOT_SIZE + 1U;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_ERANGE);
    test_xboot_close(&xboot, ret);

    /* Minimum lengths are accepted, and then reject a one-byte image */
    test_xboot_config_set(&config);
    config.slot_a_size = sizeof(mr_xboot_manifest_t);
    config.slot_b_offset = sizeof(mr_xboot_manifest_t);
    config.slot_b_size = sizeof(mr_xboot_manifest_t);
    config.state_size = sizeof(mr_xboot_state_t);
    config.state_b_offset = config.state_a_offset + config.state_size;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 0U, 1U);
        MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest),
                              -MR_ERANGE);
        MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
        mr_xboot_del(&xboot);
    }
}

MR_TEST(xboot, config_overlap) {
    test_xboot_store_t store;
    mr_xboot_config_t config;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);

    /* Slots may touch and still be distinct */
    test_xboot_config_set(&config);
    config.slot_b_offset = 100U;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    test_xboot_close(&xboot, ret);

    /* Set XBoot config */
    test_xboot_config_set(&config);
    config.state_a_offset = TEST_XBOOT_SLOT_B;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    test_xboot_close(&xboot, ret);

    test_xboot_config_set(&config);
    config.state_b_offset = config.state_a_offset + 1U;
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    test_xboot_close(&xboot, ret);

    test_xboot_config_set(&config);
    ret = test_xboot_open_config(&xboot, &store, &ops, &config);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    test_xboot_close(&xboot, ret);
}

static void test_xboot_expect_state(volatile mr_uint32_t *__test_status,
                                    const mr_xboot_state_t *state,
                                    mr_uint32_t sequence, mr_uint32_t security,
                                    mr_uint8_t active, mr_uint8_t invalid_a,
                                    mr_uint8_t invalid_b) {
    MR_TEST_EXPECT_EQ_UINT(state->sequence, sequence);
    MR_TEST_EXPECT_EQ_UINT(state->security_version, security);
    MR_TEST_EXPECT_EQ_UINT(state->active_slot, active);
    MR_TEST_EXPECT_EQ_UINT(state->invalid[MR_XBOOT_SLOT_A], invalid_a);
    MR_TEST_EXPECT_EQ_UINT(state->invalid[MR_XBOOT_SLOT_B], invalid_b);
}

MR_TEST(xboot, lifecycle) {
    test_xboot_store_t store;
    mr_xboot_config_t config;
    mr_xboot_t *created;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Blank storage boots slot A without writing */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_PTR(xboot.ops, &ops);
    MR_TEST_EXPECT_EQ_PTR(xboot.priv, &store);
    MR_TEST_EXPECT_EQ_UINT(xboot.config.product_id, TEST_XBOOT_PRODUCT_ID);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    test_xboot_expect_state(__test_status, &xboot.state, 0U, 0U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    MR_TEST_EXPECT_EQ_UINT(store.erase_calls, 0U);
    MR_TEST_EXPECT_EQ_UINT(store.program_calls, 0U);

    /* Delete XBoot instance */
    MR_TEST_EXPECT_EQ_INT(mr_xboot_del(&xboot), 0);
    MR_TEST_EXPECT_EQ_PTR(xboot.ops, MR_NULL);
    MR_TEST_EXPECT_EQ_PTR(xboot.priv, MR_NULL);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    MR_TEST_EXPECT_EQ_INT(MR_OBJECT_IS_INITED(&xboot), MR_FALSE);

    /* Dynamic object follows the same storage and reference rules */
    test_xboot_store_reset(&store);
    test_xboot_config_set(&config);
    created = mr_xboot_create(&config, &ops, &store);
    MR_TEST_ASSERT_NE_PTR(created, MR_NULL);
    MR_TEST_EXPECT_EQ_PTR(created->priv, &store);
    MR_TEST_EXPECT_EQ_UINT(created->state.active_slot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_PTR(mr_xboot_get(created), created);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_put(created), MR_FALSE);

    /* Delete XBoot instance */
    MR_TEST_EXPECT_EQ_INT(mr_xboot_del(created), 0);

    /* Create rejects the same layout init rejects */
    test_xboot_config_set(&config);
    config.slot_b_offset = 1U;
    created = mr_xboot_create(&config, &ops, &store);
    MR_TEST_EXPECT_EQ_PTR(created, MR_NULL);
    if (created != MR_NULL) {
        mr_xboot_del(created);
    }
}

static void test_xboot_plant_state(test_xboot_store_t *store, mr_size_t offset,
                                   mr_uint32_t sequence, mr_uint32_t security,
                                   mr_uint8_t active, mr_uint8_t invalid_a,
                                   mr_uint8_t invalid_b) {
    mr_xboot_state_t state;

    mr_memset(&state, 0, sizeof(state));
    state.sequence = sequence;
    state.security_version = security;
    state.active_slot = active;
    state.invalid[MR_XBOOT_SLOT_A] = invalid_a;
    state.invalid[MR_XBOOT_SLOT_B] = invalid_b;
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    test_xboot_auth_tag(&state, sizeof(state) - sizeof(state.auth), state.auth);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
    mr_memcpy(&store->image[offset], &state, sizeof(state));
}

MR_TEST(xboot, state_selects_copy) {
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);

    /* Newer copy wins, including across the sequence wrap */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 9U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 4U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 9U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 5U, 4U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 1U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 4U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 1U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 0xFFFFFFF0U, 8U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 1U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    mr_xboot_del(&xboot);

    /* A tie keeps the later copy */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 7U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 7U, 4U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 7U, 4U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* One usable copy is enough, and a bad slot name is not usable */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 3U, 6U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 3U, 6U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 3U, 6U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 3U, 6U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 3U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_RECOVERY, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 4U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 4U, 2U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 0U, 0U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    mr_xboot_del(&xboot);

    /* A hard read error is returned only when no copy is usable */
    test_xboot_store_reset(&store);
    store.read_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    test_xboot_close(&xboot, ret);

    /* Reset test state */
    test_xboot_store_reset(&store);
    store.read_short = 1;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    test_xboot_close(&xboot, ret);

    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 8U, 3U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    store.read_fault = MR_TRUE;
    store.read_fault_offset = TEST_XBOOT_STATE_A;
    store.read_fault_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 8U, 3U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 8U, 3U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.read_fault = MR_TRUE;
    store.read_fault_offset = TEST_XBOOT_STATE_B;
    store.read_fault_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 8U, 3U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, rollback_counter) {
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Both rollback operations are required before the counter is used */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 9U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.rollback = 3U;
    ops.rollback_read = test_xboot_rollback_read;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.security_version, 9U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback_updates, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 9U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.rollback = 3U;
    ops.rollback_read = test_xboot_rollback_read;
    ops.rollback_update = test_xboot_rollback_update;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    /* Authenticated state ahead of the counter raises the counter */
    MR_TEST_EXPECT_EQ_UINT(xboot.state.security_version, 9U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback, 9U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback_updates, 1U);
#else
    /* Check rollback counter */
    MR_TEST_EXPECT_EQ_UINT(xboot.state.security_version, 3U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback_updates, 0U);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 2U);
    mr_xboot_del(&xboot);

    /* A newer hardware counter replaces a lower authenticated version */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 3U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.rollback = 8U;
    ops.rollback_read = test_xboot_rollback_read;
    ops.rollback_update = test_xboot_rollback_update;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.security_version, 8U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback_updates, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Blank storage takes the hardware counter and does not raise it */
    test_xboot_store_reset(&store);
    store.rollback = 6U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.security_version, 6U);
    MR_TEST_EXPECT_EQ_UINT(store.rollback_updates, 0U);
    mr_xboot_del(&xboot);

#if defined(MR_USE_MODULE_XBOOT_AUTH)
    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 9U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.rollback = 3U;
    store.rollback_update_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    MR_TEST_EXPECT_EQ_UINT(store.rollback, 3U);
    test_xboot_close(&xboot, ret);
    store.rollback_update_error = 0;
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    store.rollback_read_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    test_xboot_close(&xboot, ret);
}

MR_TEST(xboot, update_commits) {
    mr_xboot_state_t state_a, state_b;
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Active A, so the first image lands in B */
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(xboot.update.slot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_UINT(xboot.update.offset, TEST_XBOOT_SLOT_B);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload, 3U);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, &test_xboot_payload[3],
                                sizeof(test_xboot_payload) - 3U);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.update.written, sizeof(test_xboot_payload));
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    test_xboot_expect_image(__test_status, &store, TEST_XBOOT_SLOT_B, 1U);
    test_xboot_expect_blank(__test_status, &store, TEST_XBOOT_SLOT_A);
    test_xboot_expect_state(__test_status, &xboot.state, 1U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);

    /* The next image lands back in A and both state copies match */
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 2U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.update.slot, MR_XBOOT_SLOT_A);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_image(__test_status, &store, TEST_XBOOT_SLOT_A, 2U);
    test_xboot_expect_image(__test_status, &store, TEST_XBOOT_SLOT_B, 1U);
    test_xboot_expect_state(__test_status, &xboot.state, 2U, 2U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &state_a);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_B, &state_b);
    test_xboot_expect_state(__test_status, &state_a, 2U, 2U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_expect_state(__test_status, &state_b, 2U, 2U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_end(&xboot), -MR_EINVAL);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, update_rejects) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 5U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Set XBoot manifest */
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID + 1U, 5U, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_EINVAL);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 5U, 0U);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_EINVAL);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 4U, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_EPERM);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 5U,
                            TEST_XBOOT_SLOT_SIZE);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_ERANGE);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);

    /* The same security version may begin, and a second begin is busy */
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 5U, 1U);
    test_xboot_seal(&manifest, test_xboot_payload, 1U);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest),
                              -MR_EBUSY);
        MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_TRUE);
        mr_xboot_update_abort(&xboot);
    }

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ops.erase = MR_NULL;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 0U, 1U);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_ENOSYS);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ops.program = MR_NULL;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_begin(&xboot, &manifest), -MR_ENOSYS);
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, update_failures) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_state_t saved;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_uint8_t chunk;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));

    /* Writes outside an active update are rejected */
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_write(&xboot, test_xboot_payload, 1U),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_end(&xboot), -MR_EINVAL);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_write(&xboot, test_xboot_payload, 0U),
                          0);
    MR_TEST_EXPECT_EQ_UINT(xboot.update.written, 0U);
    MR_TEST_EXPECT_EQ_INT(
        mr_xboot_update_write(&xboot, test_xboot_payload,
                              sizeof(test_xboot_payload) + 1U),
        -MR_ERANGE);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(xboot.update.written, 0U);

    /* A short program drops the update */
    store.program_short = 1;
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    store.program_short = -1;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_end(&xboot), -MR_EINVAL);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Abort leaves a partial image uncommitted */
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    chunk = test_xboot_payload[0];
    ret = mr_xboot_update_write(&xboot, &chunk, 1U);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_end(&xboot), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_TRUE);
    mr_xboot_update_abort(&xboot);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_update_write(&xboot, &chunk, 1U),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Manifest program failure keeps the previous state */
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.program_fault = MR_TRUE;
    store.program_fault_offset = TEST_XBOOT_SLOT_B;
    store.program_fault_error = -MR_EIO;
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    test_xboot_expect_state(__test_status, &xboot.state, 0U, 0U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_expect_blank(__test_status, &store, TEST_XBOOT_STATE_A);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* The first state copy still wins when the second erase fails */
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.erase_calls = 0U;
    store.erase_fail_at = 2U;
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    test_xboot_expect_state(__test_status, &xboot.state, 1U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    test_xboot_expect_state(__test_status, &saved, 1U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    test_xboot_expect_blank(__test_status, &store, TEST_XBOOT_STATE_B);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Open XBoot */
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 1U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, select_slot) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 2U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 2U,
                           sizeof(test_xboot_payload));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Check XBoot select */
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_UINT(xboot.launch.offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_MAX),
                          -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_RECOVERY),
                          -MR_EINVAL);
#else
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_RECOVERY),
                          -MR_ENOSYS);
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    mr_xboot_del(&xboot);

    /* Manifest fields are checked before an image is launched */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 1U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A,
                           TEST_XBOOT_PRODUCT_ID + 1U, 2U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EPERM);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_B), -MR_EPERM);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A,
                           TEST_XBOOT_PRODUCT_ID + 1U, 2U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 2U,
                           0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_B), -MR_EINVAL);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 2U,
                            TEST_XBOOT_SLOT_SIZE);
    mr_memcpy(&store.image[TEST_XBOOT_SLOT_A], &manifest, sizeof(manifest));
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EINVAL);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 1U, 0U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EINVAL);
    store.read_error = -MR_EIO;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EIO);
    store.read_error = 0;
    store.read_short = 4;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EIO);
    mr_xboot_del(&xboot);

    /* A failed select still clears the previous launch */
    test_xboot_store_reset(&store);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 0U,
                           sizeof(test_xboot_payload));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_A);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 0U, 1U);
    test_xboot_seal(&manifest, test_xboot_payload, 1U);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_B), -MR_EBUSY);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, start_sources) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_source_t source;
    mr_xboot_state_t saved;
    mr_xboot_ops_t ops;
    mr_uint32_t jumps;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Power-on and restart stay on the active image */
    source = MR_XBOOT_SOURCE_POWER_ON;
    while (source <= MR_XBOOT_SOURCE_RESTART) {
        store.source = source;
        jumps = store.jump_calls;
        ret = test_xboot_boot(&xboot);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        MR_TEST_EXPECT_EQ_UINT(store.jump_calls, jumps + 1U);
        MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                               TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
        MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
        source = (mr_xboot_source_t)(source + 1);
    }

    /* Start XBoot */
    store.source = MR_XBOOT_SOURCE_RESCUE;
    jumps = store.jump_calls;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, jumps);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);

    store.source = MR_XBOOT_SOURCE_MAX;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_EINVAL);
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    store.source = MR_XBOOT_SOURCE_RECOVERY;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), 0);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
#else
    store.source = MR_XBOOT_SOURCE_RECOVERY;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_ENOSYS);
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, jumps);
    mr_xboot_del(&xboot);

    /* Rollback commits the other slot before jumping */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_ROLLBACK;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    test_xboot_expect_state(__test_status, &saved, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_ROLLBACK;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 1U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Rollback does not save when the other slot cannot xboot */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 1U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_ROLLBACK;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    jumps = store.jump_calls;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_EPERM);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, jumps);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
    test_xboot_expect_blank(__test_status, &store, TEST_XBOOT_STATE_B);
    ops.erase = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_EPERM);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_ROLLBACK;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ops.erase = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 0U);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Start refuses an open update and missing xboot operations */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 0U, 1U);
    test_xboot_seal(&manifest, test_xboot_payload, 1U);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_EBUSY);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ops.source = MR_NULL;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_ENOSYS);
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ops.jump = MR_NULL;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_start(&xboot), -MR_ENOSYS);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}

MR_TEST(xboot, serial_number) {
    mr_uint8_t sn[TEST_XBOOT_SN_SIZE];
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    const mr_uint8_t written[] = {0x53U, 0x4EU, 0x30U, 0x31U};
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ops.sn_read = MR_NULL;
    ops.sn_write = MR_NULL;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_read(&xboot, sn, sizeof(sn)), -MR_ENOSYS);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_write(&xboot, written, sizeof(written)),
                          -MR_ENOSYS);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    test_xboot_store_reset(&store);
    test_xboot_ops_init(&ops);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_write(&xboot, written, sizeof(written)),
                          (mr_ssize_t)sizeof(written));
    mr_memset(sn, 0, sizeof(sn));
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_read(&xboot, sn, sizeof(sn)),
                          (mr_ssize_t)sizeof(written));
    MR_TEST_EXPECT_EQ_INT(mr_memcmp(sn, written, sizeof(written)), 0);
    store.sn_error = -MR_EIO;
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_read(&xboot, sn, sizeof(sn)), -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_sn_write(&xboot, written, sizeof(written)),
                          -MR_EIO);
    mr_xboot_del(&xboot);
}

static void test_xboot_plant_apps(test_xboot_store_t *store,
                                  mr_uint8_t active) {
    test_xboot_plant_state(store, TEST_XBOOT_STATE_A, 4U, 1U, active, 0U, 0U);
    test_xboot_plant_state(store, TEST_XBOOT_STATE_B, 4U, 1U, active, 0U, 0U);
    test_xboot_plant_image(store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    test_xboot_plant_image(store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
}

MR_TEST(xboot, xboot_fallback) {
    test_xboot_store_t store;
    mr_xboot_state_t saved;
    mr_uint32_t sequence;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);

    /* Active image missing: power-on activates the other APP before xboot */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_B, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Both APPs missing: recovery, or rescue when recovery is absent */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.source = MR_XBOOT_SOURCE_RESTART;
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    /* Check XBoot fallback */
    test_xboot_plant_image(&store, TEST_XBOOT_RECOVERY, TEST_XBOOT_PRODUCT_ID,
                           0U, sizeof(test_xboot_payload));
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    sequence = xboot.state.sequence;
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    /* Check XBoot fallback */
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_RECOVERY + sizeof(mr_xboot_manifest_t));
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 1U);
#else
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 0U);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, sequence);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    MR_TEST_EXPECT_EQ_UINT(saved.sequence, 4U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Recovery image rejected: rescue, still without an A/B write */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 0U);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    test_xboot_expect_blank(__test_status, &store, TEST_XBOOT_STATE_B);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Watchdog retires the active APP before the other APP runs */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    store.source = MR_XBOOT_SOURCE_WATCHDOG;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 6U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Watchdog still retires the active APP when the other APP is missing */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_WATCHDOG;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 1U, 0U);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Update source adopts a verified inactive image */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    store.source = MR_XBOOT_SOURCE_UPDATE;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* A bad staged image is retired before the old APP continues */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_UPDATE;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 1U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* The first APP jump to return is retired; the other APP runs */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    store.jump_fail_left = 1U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 2U);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    test_xboot_expect_state(__test_status, &xboot.state, 6U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 1U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Every APP and recovery jump returning ends in rescue */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    /* Check XBoot fallback */
    test_xboot_plant_image(&store, TEST_XBOOT_RECOVERY, TEST_XBOOT_PRODUCT_ID,
                           0U, sizeof(test_xboot_payload));
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    store.jump_fail_left = 4U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    MR_TEST_EXPECT_EQ_UINT(saved.invalid[MR_XBOOT_SLOT_A], 1U);
    MR_TEST_EXPECT_EQ_UINT(saved.invalid[MR_XBOOT_SLOT_B], 1U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}

#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
MR_TEST(xboot, recovery_slot) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_state_t saved;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);

    /* Recovery ignores the APP security floor and does not save state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 9U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_RECOVERY, TEST_XBOOT_PRODUCT_ID,
                           1U, sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_RECOVERY;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_RECOVERY);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_RECOVERY);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_RECOVERY + sizeof(mr_xboot_manifest_t));
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    MR_TEST_EXPECT_EQ_UINT(saved.sequence, 4U);
    MR_TEST_EXPECT_EQ_UINT(saved.active_slot, MR_XBOOT_SLOT_A);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* A bad recovery manifest becomes rescue */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID + 1U, 1U,
                            sizeof(test_xboot_payload));
    mr_memcpy(&store.image[TEST_XBOOT_RECOVERY], &manifest, sizeof(manifest));
    store.source = MR_XBOOT_SOURCE_RECOVERY;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 0U);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* A recovery jump that returns also becomes rescue */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_RECOVERY, TEST_XBOOT_PRODUCT_ID,
                           1U, sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_RECOVERY;
    store.jump_fail_left = 1U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_calls, 1U);
    MR_TEST_EXPECT_EQ_INT(xboot.launch.slot, MR_XBOOT_SLOT_MAX);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    MR_TEST_EXPECT_EQ_UINT(saved.sequence, 4U);
    MR_TEST_EXPECT_EQ_UINT(saved.invalid[MR_XBOOT_SLOT_A], 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */

#if defined(MR_USE_MODULE_XBOOT_SHA256)
MR_TEST(xboot, image_integrity) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* A wrong image hash is rejected before the slot becomes active */
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    /* Check image integrity */
    test_xboot_sign_manifest(&manifest);
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.active_slot, MR_XBOOT_SLOT_A);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* program() can report a full write while changing a stored byte */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 2U, 0U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 0U,
                           sizeof(test_xboot_payload));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.corrupt_program = MR_TRUE;
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    store.corrupt_program = MR_FALSE;
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.active_slot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 2U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* A planted image with a bad hash does not select */
    test_xboot_store_reset(&store);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.image[TEST_XBOOT_SLOT_A + offsetof(mr_xboot_manifest_t, image_hash)]
        ^= 0x01U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.hash_begins = 0U;
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
MR_TEST(xboot, manifest_signature) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_digest(test_xboot_payload, sizeof(test_xboot_payload),
                      manifest.image_hash);
    store.verify_calls = 0U;
    store.erase_calls = 0U;
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EINVAL);
    MR_TEST_EXPECT_EQ_UINT(store.verify_calls, 1U);
    MR_TEST_EXPECT_EQ_UINT(store.erase_calls, 0U);
    MR_TEST_EXPECT_EQ_INT(xboot.update.active, MR_FALSE);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.image[TEST_XBOOT_SLOT_A + offsetof(mr_xboot_manifest_t, signature)]
        = 0U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(mr_xboot_select(&xboot, MR_XBOOT_SLOT_A), -MR_EINVAL);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */

#if defined(MR_USE_MODULE_XBOOT_AUTH)
MR_TEST(xboot, state_auth) {
    test_xboot_store_t store;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);

    /* A tampered copy is ignored; the intact copy remains */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 3U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_B, 8U, 2U,
                           (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    store.image[TEST_XBOOT_STATE_B] ^= 0x01U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 3U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Both copies tampered looks like empty storage */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 3U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.image[TEST_XBOOT_STATE_A] ^= 0x01U;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 0U, 0U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* Reset test state */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 3U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.auth_error = -MR_EIO;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);
    test_xboot_close(&xboot, ret);
}
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

#if defined(MR_USE_MODULE_XBOOT_FAST)
MR_TEST(xboot, fast_cache) {
    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE];
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_state_t state;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);
    test_xboot_store_reset(&store);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_digest(&manifest, sizeof(manifest), digest);
    MR_TEST_EXPECT_EQ_INT(
        mr_memcmp(xboot.state.manifest_digest[MR_XBOOT_SLOT_B], digest,
                  sizeof(digest)),
        0);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* An unchanged manifest skips the image hash and the signature */
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.hash_begins = 0U;
    store.hash_bytes = 0U;
    store.verify_calls = 0U;
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.hash_begins, 1U);
    MR_TEST_EXPECT_EQ_UINT(store.hash_bytes, sizeof(manifest));
    MR_TEST_EXPECT_EQ_UINT(store.verify_calls, 0U);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);

    /* A stale cache misses while the unchanged manifest still verifies */
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &state);
    state.manifest_digest[MR_XBOOT_SLOT_B][0] ^= 0x01U;
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    /* Check fast cache */
    test_xboot_auth_tag(&state, sizeof(state) - sizeof(state.auth), state.auth);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
    mr_memcpy(&store.image[TEST_XBOOT_STATE_A], &state, sizeof(state));
    mr_memcpy(&store.image[TEST_XBOOT_STATE_B], &state, sizeof(state));
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.hash_begins = 0U;
    store.verify_calls = 0U;
    ret = mr_xboot_select(&xboot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_GT_UINT(store.hash_begins, 1U);
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    /* Check fast cache */
    MR_TEST_EXPECT_GT_UINT(store.verify_calls, 0U);
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
    mr_xboot_del(&xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT_FAST) */

static mr_bool_t test_xboot_cut_power(mr_xboot_t *xboot,
                                      test_xboot_store_t *store) {
    /* Keep the mutable fixture in the caller across the nonlocal jump. */
    if (setjmp(store->reset_env) != 0) {
        return MR_TRUE;
    }
    store->reset_offset = TEST_XBOOT_SLOT_B;
    store->reset_armed = MR_TRUE;
    mr_xboot_update_end(xboot);
    store->reset_armed = MR_FALSE;
    return MR_FALSE;
}

MR_TEST(xboot, power_loss) {
    mr_xboot_manifest_t manifest;
    test_xboot_store_t store;
    mr_xboot_state_t saved;
    mr_xboot_ops_t ops;
    mr_xboot_t xboot;
    mr_err_t ret;

    /* Init XBoot */
    test_xboot_ops_init(&ops);

    /* Half an image, then a reset, still boots the old APP */
    test_xboot_store_reset(&store);
    test_xboot_plant_state(&store, TEST_XBOOT_STATE_A, 4U, 1U,
                           (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    test_xboot_plant_image(&store, TEST_XBOOT_SLOT_A, TEST_XBOOT_PRODUCT_ID, 1U,
                           sizeof(test_xboot_payload));
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 2U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload, 1U);
    MR_TEST_EXPECT_EQ_INT(ret, 0);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    MR_TEST_EXPECT_EQ_UINT(xboot.state.sequence, 4U);
    mr_xboot_del(&xboot);

    /* A finished update is the image that runs after the next init */
    test_xboot_store_reset(&store);
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_manifest_set(&manifest, TEST_XBOOT_PRODUCT_ID, 1U,
                            sizeof(test_xboot_payload));
    test_xboot_seal(&manifest, test_xboot_payload, sizeof(test_xboot_payload));
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_ASSERT_EQ_INT(ret, 0);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.active_slot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    mr_xboot_del(&xboot);

    /* Manifest is stored, then power fails before state A is touched */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(test_xboot_cut_power(&xboot, &store), MR_TRUE);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.active_slot, MR_XBOOT_SLOT_A);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    mr_xboot_del(&xboot);

    /* state A erase fails: the new manifest is not committed */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.erase_calls = 0U;
    store.erase_fail_at = 1U;
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 4U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    mr_xboot_del(&xboot);

    /* state A program fails after its erase: the older copy still boots */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.program_fault = MR_TRUE;
    store.program_fault_offset = TEST_XBOOT_STATE_A;
    store.program_fault_error = -MR_EIO;
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    store.program_fault = MR_FALSE;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_expect_state(__test_status, &xboot.state, 4U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_A, 0U, 0U);
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_A + sizeof(mr_xboot_manifest_t));
    mr_xboot_del(&xboot);

    /* state B program fails: the first copy is enough after the next init */
    test_xboot_store_reset(&store);
    test_xboot_plant_apps(&store, (mr_uint8_t)MR_XBOOT_SLOT_A);
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_begin(&xboot, &manifest);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = mr_xboot_update_write(&xboot, test_xboot_payload,
                                sizeof(test_xboot_payload));
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    store.program_fault = MR_TRUE;
    store.program_fault_offset = TEST_XBOOT_STATE_B;
    store.program_fault_error = -MR_EIO;
    ret = mr_xboot_update_end(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, -MR_EIO);

    /* Delete XBoot instance */
    mr_xboot_del(&xboot);
    store.program_fault = MR_FALSE;
    store.source = MR_XBOOT_SOURCE_POWER_ON;
    ret = test_xboot_open(&xboot, &store, &ops);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    test_xboot_load_state(&store, TEST_XBOOT_STATE_A, &saved);
    test_xboot_expect_state(__test_status, &saved, 5U, 1U,
                            (mr_uint8_t)MR_XBOOT_SLOT_B, 0U, 0U);
    ret = test_xboot_boot(&xboot);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_UINT(xboot.state.active_slot, MR_XBOOT_SLOT_B);
    MR_TEST_EXPECT_EQ_UINT(store.jump_offset,
                           TEST_XBOOT_SLOT_B + sizeof(mr_xboot_manifest_t));
    mr_xboot_del(&xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT) */
#endif /* defined(MR_USE_TEST) */
