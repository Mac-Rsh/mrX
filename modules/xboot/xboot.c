/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xboot/mr_xboot.h>
#if defined(MR_USE_MODULE_XBOOT)
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>

/* Xboot clazzes(static & dynamic) */
static void xboot_statik_release(mr_object_t *obj);
static void xboot_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xboot, xboot_statik_release, xboot_dynamic_release, MR_NULL);

static mr_bool_t xboot_region_is_valid(mr_uint64_t offset, mr_uint64_t size,
                                       mr_uint64_t min_size) {
    return ((size >= min_size) && (offset <= (MR_UINT64_MAX - size)));
}

static mr_bool_t xboot_region_overlaps(mr_uint64_t a_offset, mr_uint64_t a_size,
                                       mr_uint64_t b_offset,
                                       mr_uint64_t b_size) {
    if (a_offset <= b_offset) {
        return (a_size > (b_offset - a_offset));
    }
    return (b_size > (a_offset - b_offset));
}

static mr_err_t xboot_config_check(const mr_xboot_config_t *config) {
    mr_uint64_t manifest_size, state_size;

    /* Check region bounds */
    manifest_size = sizeof(mr_xboot_manifest_t);
    state_size = sizeof(mr_xboot_state_t);
    if ((!xboot_region_is_valid(config->slot_a_offset, config->slot_a_size,
                                manifest_size))
        || (!xboot_region_is_valid(config->slot_b_offset, config->slot_b_size,
                                   manifest_size))
        || (!xboot_region_is_valid(config->state_a_offset, config->state_size,
                                   state_size))
        || (!xboot_region_is_valid(config->state_b_offset, config->state_size,
                                   state_size))) {
        return -MR_ERANGE;
    }
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    if (!xboot_region_is_valid(config->recovery_offset, config->recovery_size,
                               manifest_size)) {
        return -MR_ERANGE;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */

    /* Check region overlap */
    if (xboot_region_overlaps(config->slot_a_offset, config->slot_a_size,
                              config->slot_b_offset, config->slot_b_size)
        || xboot_region_overlaps(config->slot_a_offset, config->slot_a_size,
                                 config->state_a_offset, config->state_size)
        || xboot_region_overlaps(config->slot_a_offset, config->slot_a_size,
                                 config->state_b_offset, config->state_size)
        || xboot_region_overlaps(config->slot_b_offset, config->slot_b_size,
                                 config->state_a_offset, config->state_size)
        || xboot_region_overlaps(config->slot_b_offset, config->slot_b_size,
                                 config->state_b_offset, config->state_size)
        || xboot_region_overlaps(config->state_a_offset, config->state_size,
                                 config->state_b_offset, config->state_size)) {
        return -MR_EINVAL;
    }
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    if (xboot_region_overlaps(config->recovery_offset, config->recovery_size,
                              config->slot_a_offset, config->slot_a_size)
        || xboot_region_overlaps(config->recovery_offset, config->recovery_size,
                                 config->slot_b_offset, config->slot_b_size)
        || xboot_region_overlaps(config->recovery_offset, config->recovery_size,
                                 config->state_a_offset, config->state_size)
        || xboot_region_overlaps(config->recovery_offset, config->recovery_size,
                                 config->state_b_offset, config->state_size)) {
        return -MR_EINVAL;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    return 0;
}

static mr_err_t xboot_read(mr_xboot_t *xboot, mr_uint64_t offset, void *data,
                           mr_uint64_t size) {
    mr_int64_t ret;

    /* Read data */
    ret = xboot->ops->read(xboot, offset, data, size);
    if (ret < 0) {
        return (mr_err_t)ret;
    }
    if ((mr_uint64_t)ret != size) {
        return -MR_EIO;
    }
    return 0;
}

#if defined(MR_USE_MODULE_XBOOT_AUTH) || defined(MR_USE_MODULE_XBOOT_SHA256)
static mr_bool_t xboot_bytes_equal(const mr_uint8_t *a, const mr_uint8_t *b,
                                   mr_size_t size) {
    mr_uint8_t diff;

    /* Compare without an early exit */
    diff = 0U;
    while (size != 0U) {
        size--;
        diff |= (mr_uint8_t)(a[size] ^ b[size]);
    }
    return (diff == 0U);
}
#endif /* state authentication or image hashing */

static mr_err_t xboot_state_check(mr_xboot_t *xboot, mr_xboot_state_t *state) {
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    mr_uint8_t tag[MR_XBOOT_SHA256_SIZE];
    mr_size_t size;
    mr_err_t ret;

    /* Authenticate state prefix */
    size = sizeof(*state) - sizeof(state->auth);
    ret = xboot->ops->auth(xboot, state, size, tag);
    if (ret != 0) {
        mr_memset(tag, 0, sizeof(tag));
        return ret;
    }
    if (!xboot_bytes_equal(state->auth, tag, sizeof(tag))) {
        ret = -MR_ENOENT;
    } else {
        ret = 0;
    }
    mr_memset(tag, 0, sizeof(tag));
    if (ret != 0) {
        return ret;
    }
#else
    MR_IGNORE(xboot);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    /* Check active slot */
    if ((state->active_slot != (mr_uint8_t)MR_XBOOT_SLOT_A)
        && (state->active_slot != (mr_uint8_t)MR_XBOOT_SLOT_B)) {
        return -MR_ENOENT;
    }
    return 0;
}

static mr_bool_t xboot_sequence_is_newer(mr_uint32_t a, mr_uint32_t b) {
    mr_uint32_t delta;

    /* Compare wraparound sequences */
    delta = a - b;
    return ((delta != 0U) && (delta < 0x80000000U));
}

static mr_err_t xboot_rollback_sync(mr_xboot_t *xboot, mr_bool_t state_loaded) {
    mr_uint32_t version;
    mr_err_t ret;

    /* Check rollback operations */
    if ((!xboot->ops->rollback_read) || (!xboot->ops->rollback_update)) {
        return 0;
    }

    /* Read rollback counter */
    ret = xboot->ops->rollback_read(xboot, &version);
    if (ret != 0) {
        return ret;
    }
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    /* Raise lagging rollback counter */
    if ((xboot->state.security_version > version) && (state_loaded)) {
        ret = xboot->ops->rollback_update(xboot, xboot->state.security_version);
        if (ret != 0) {
            return ret;
        }
        version = xboot->state.security_version;
    }
#else
    MR_IGNORE(state_loaded);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    /* Save rollback counter */
    xboot->state.security_version = version;
    return 0;
}

static mr_err_t xboot_state_load(mr_xboot_t *xboot) {
    mr_xboot_state_t state[2];
    mr_xboot_state_t *chosen;
    mr_uint64_t offset[2];
    mr_err_t ret[2];
    mr_err_t error;
    mr_size_t i;

    /* Read both copies */
    offset[0] = xboot->config.state_a_offset;
    offset[1] = xboot->config.state_b_offset;
    for (i = 0U; i < MR_ARRAY_SIZE(state); i++) {
        ret[i] = xboot_read(xboot, offset[i], &state[i], sizeof(state[i]));
        if (ret[i] == 0) {
            ret[i] = xboot_state_check(xboot, &state[i]);
        }
    }

    /* Find newest usable copy */
    chosen = MR_NULL;
    error = 0;
    for (i = 0U; i < MR_ARRAY_SIZE(state); i++) {
        if (ret[i] != 0) {
            if ((ret[i] != -MR_ENOENT) && (error == 0)) {
                error = ret[i];
            }
            continue;
        }
        /* Prefer later copy on a tie */
        if ((!chosen) || (state[i].sequence == chosen->sequence)
            || xboot_sequence_is_newer(state[i].sequence, chosen->sequence)) {
            chosen = &state[i];
        }
    }
    if (chosen) {
        mr_memcpy(&xboot->state, chosen, sizeof(xboot->state));
        return xboot_rollback_sync(xboot, MR_TRUE);
    }
    if (error != 0) {
        return error;
    }

    /* Start from slot A */
    mr_memset(&xboot->state, 0, sizeof(xboot->state));
    xboot->state.active_slot = (mr_uint8_t)MR_XBOOT_SLOT_A;
    return xboot_rollback_sync(xboot, MR_FALSE);
}

static mr_err_t xboot_init(mr_xboot_t *xboot, const mr_clazz_t *clazz,
                           const mr_xboot_config_t *config,
                           const mr_xboot_ops_t *ops, void *priv) {
    mr_err_t ret;

    /* Check configuration */
    ret = xboot_config_check(config);
    if (ret != 0) {
        return ret;
    }

    /* Init xboot */
    mr_memcpy(&xboot->config, config, sizeof(xboot->config));
    mr_memset(&xboot->state, 0, sizeof(xboot->state));
    mr_memset(&xboot->update, 0, sizeof(xboot->update));
    mr_memset(&xboot->launch, 0, sizeof(xboot->launch));
    xboot->launch.slot = MR_XBOOT_SLOT_MAX;
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_memset(&xboot->verify, 0, sizeof(xboot->verify));
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    xboot->ops = ops;
    xboot->priv = priv;

    /* Load persistent state */
    ret = xboot_state_load(xboot);
    if (ret != 0) {
        return ret;
    }

    /* Init object */
    return mr_object_init((mr_object_t *)xboot, clazz);
}

mr_err_t mr_xboot_init(mr_xboot_t *xboot, const mr_xboot_config_t *config,
                       const mr_xboot_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xboot);

    /* Check parameter */
    MR_ASSERT(xboot != MR_NULL);
    MR_ASSERT(config != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Init xboot */
    return xboot_init(xboot, clazz, config, ops, priv);
}

mr_xboot_t *mr_xboot_create(const mr_xboot_config_t *config,
                            const mr_xboot_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xboot);
    mr_xboot_t *xboot;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(config != MR_NULL);
    MR_ASSERT(ops != MR_NULL);

    /* Create xboot */
    xboot = mr_malloc(sizeof(mr_xboot_t));
    if (!xboot) {
        return MR_NULL;
    }

    /* Init xboot */
    ret = xboot_init(xboot, clazz, config, ops, priv);
    if (ret != 0) {
        mr_free(xboot);
        return MR_NULL;
    }
    return xboot;
}

mr_err_t mr_xboot_del(mr_xboot_t *xboot) {
    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));

    /* Delete object */
    mr_object_del((mr_object_t *)xboot);
    return 0;
}

#if defined(MR_USE_MODULE_XBOOT_SHA256)
static mr_err_t xboot_hash(mr_xboot_t *xboot, const void *data, mr_size_t size,
                           mr_uint8_t digest[MR_XBOOT_SHA256_SIZE]) {
    mr_err_t ret;

    /* Hash data */
    ret = xboot->ops->hash_begin(xboot);
    if (ret != 0) {
        return ret;
    }
    ret = xboot->ops->hash_update(xboot, data, size);
    if (ret != 0) {
        return ret;
    }
    return xboot->ops->hash_end(xboot, digest);
}
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

mr_err_t mr_xboot_update_begin(mr_xboot_t *xboot,
                               mr_xboot_manifest_t *manifest) {
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE];
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
    mr_uint64_t offset, size;
    mr_xboot_slot_t slot;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));
    MR_ASSERT(manifest != MR_NULL);

    /* Check update operations */
    if (xboot->update.active) {
        return -MR_EBUSY;
    }
    if ((!xboot->ops->erase) || (!xboot->ops->program)) {
        return -MR_ENOSYS;
    }
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    if ((!xboot->ops->hash_begin) || (!xboot->ops->hash_update)
        || (!xboot->ops->hash_end)) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    if (!xboot->ops->verify) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    if (!xboot->ops->auth) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    /* Check manifest */
    if ((manifest->product_id != xboot->config.product_id)
        || (manifest->image_size == 0U)) {
        return -MR_EINVAL;
    }
    if (manifest->security_version < xboot->state.security_version) {
        return -MR_EPERM;
    }

    /* Select inactive slot */
    if (xboot->state.active_slot == (mr_uint8_t)MR_XBOOT_SLOT_A) {
        slot = MR_XBOOT_SLOT_B;
        offset = xboot->config.slot_b_offset;
        size = xboot->config.slot_b_size;
    } else {
        slot = MR_XBOOT_SLOT_A;
        offset = xboot->config.slot_a_offset;
        size = xboot->config.slot_a_size;
    }
    if (manifest->image_size > (size - sizeof(*manifest))) {
        return -MR_ERANGE;
    }

#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    /* Verify manifest signature */
    ret = xboot_hash(xboot, manifest,
                     sizeof(*manifest) - sizeof(manifest->signature), digest);
    if (ret != 0) {
        return ret;
    }
    ret = xboot->ops->verify(xboot, manifest->key_id, digest,
                             manifest->signature);
    if (ret != 0) {
        return ret;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */

    /* Erase target slot */
    ret = xboot->ops->erase(xboot, offset, size);
    if (ret != 0) {
        return ret;
    }
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    /* Start image hash */
    ret = xboot->ops->hash_begin(xboot);
    if (ret != 0) {
        return ret;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

    /* Begin update */
    mr_memcpy(&xboot->update.manifest, manifest,
              sizeof(xboot->update.manifest));
    xboot->update.offset = offset;
    xboot->update.size = size;
    xboot->update.written = 0U;
    xboot->update.slot = slot;
    xboot->update.active = MR_TRUE;
    return 0;
}

static mr_err_t xboot_program(mr_xboot_t *xboot, mr_uint64_t offset,
                              const void *data, mr_uint64_t size) {
    mr_int64_t ret;

    /* Program data */
    ret = xboot->ops->program(xboot, offset, data, size);
    if (ret < 0) {
        return (mr_err_t)ret;
    }
    if ((mr_uint64_t)ret != size) {
        return -MR_EIO;
    }
    return 0;
}

mr_err_t mr_xboot_update_write(mr_xboot_t *xboot, const void *data,
                               mr_size_t size) {
    mr_uint64_t offset;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));
    MR_ASSERT(data != MR_NULL);

    /* Check update */
    if (!xboot->update.active) {
        return -MR_EINVAL;
    }
    if ((mr_uint64_t)size
        > (xboot->update.manifest.image_size - xboot->update.written)) {
        return -MR_ERANGE;
    }
    if (size == 0U) {
        return 0;
    }

    /* Program image */
    offset = xboot->update.offset + sizeof(xboot->update.manifest)
           + xboot->update.written;
    ret = xboot_program(xboot, offset, data, size);
    if (ret != 0) {
        xboot->update.active = MR_FALSE;
        return ret;
    }
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    /* Update image hash */
    ret = xboot->ops->hash_update(xboot, data, size);
    if (ret != 0) {
        xboot->update.active = MR_FALSE;
        return ret;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    xboot->update.written += size;
    return 0;
}

#if defined(MR_USE_MODULE_XBOOT_SHA256)
static mr_err_t xboot_hash_image(mr_xboot_t *xboot, mr_uint64_t offset,
                                 mr_uint64_t size,
                                 mr_uint8_t digest[MR_XBOOT_SHA256_SIZE]) {
    mr_size_t chunk;
    mr_err_t ret;

    /* Start image hash */
    ret = xboot->ops->hash_begin(xboot);
    if (ret != 0) {
        return ret;
    }

    /* Hash image */
    while (size != 0U) {
        chunk = (size > sizeof(xboot->verify.buffer))
                  ? sizeof(xboot->verify.buffer)
                  : (mr_size_t)size;
        ret = xboot_read(xboot, offset, xboot->verify.buffer, chunk);
        if (ret != 0) {
            return ret;
        }
        ret = xboot->ops->hash_update(xboot, xboot->verify.buffer, chunk);
        if (ret != 0) {
            return ret;
        }
        offset += chunk;
        size -= chunk;
    }
    return xboot->ops->hash_end(xboot, digest);
}
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

static mr_err_t xboot_state_save(mr_xboot_t *xboot, mr_xboot_state_t *state) {
    mr_err_t ret;

    /* Check storage operations */
    if ((!xboot->ops->erase) || (!xboot->ops->program)) {
        return -MR_ENOSYS;
    }
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    if (!xboot->ops->auth) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    /* Prepare state */
    state->sequence++;
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    ret = xboot->ops->auth(xboot, state, sizeof(*state) - sizeof(state->auth),
                           state->auth);
    if (ret != 0) {
        return ret;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */

    /* Save first copy */
    ret = xboot->ops->erase(xboot, xboot->config.state_a_offset,
                            xboot->config.state_size);
    if (ret != 0) {
        return ret;
    }
    ret = xboot_program(xboot, xboot->config.state_a_offset, state,
                        sizeof(*state));
    if (ret != 0) {
        return ret;
    }
    mr_memcpy(&xboot->state, state, sizeof(xboot->state));

    /* Save second copy */
    ret = xboot->ops->erase(xboot, xboot->config.state_b_offset,
                            xboot->config.state_size);
    if (ret != 0) {
        return ret;
    }
    return xboot_program(xboot, xboot->config.state_b_offset, state,
                         sizeof(*state));
}

mr_err_t mr_xboot_update_end(mr_xboot_t *xboot) {
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE];
    mr_uint64_t image_offset;
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    mr_xboot_state_t state;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));

    /* Check update */
    if (!xboot->update.active) {
        return -MR_EINVAL;
    }
    if (xboot->update.written != xboot->update.manifest.image_size) {
        return -MR_EINVAL;
    }

#if defined(MR_USE_MODULE_XBOOT_SHA256)
    /* Check image hash */
    ret = xboot->ops->hash_end(xboot, digest);
    if (ret != 0) {
        goto _exit;
    }
    if (!xboot_bytes_equal(digest, xboot->update.manifest.image_hash,
                           sizeof(digest))) {
        ret = -MR_EINVAL;
        goto _exit;
    }

    /* Verify programmed image */
    image_offset = xboot->update.offset + sizeof(xboot->update.manifest);
    ret = xboot_hash_image(xboot, image_offset,
                           xboot->update.manifest.image_size, digest);
    if (ret != 0) {
        goto _exit;
    }
    if (!xboot_bytes_equal(digest, xboot->update.manifest.image_hash,
                           sizeof(digest))) {
        ret = -MR_EINVAL;
        goto _exit;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

    /* Prepare state */
    mr_memcpy(&state, &xboot->state, sizeof(state));
    state.active_slot = (mr_uint8_t)xboot->update.slot;
    state.invalid[xboot->update.slot] = 0U;
    state.security_version = xboot->update.manifest.security_version;
#if defined(MR_USE_MODULE_XBOOT_FAST)
    /* Cache manifest digest */
    ret = xboot_hash(xboot, &xboot->update.manifest,
                     sizeof(xboot->update.manifest),
                     state.manifest_digest[xboot->update.slot]);
    if (ret != 0) {
        goto _exit;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_FAST) */

    /* Commit manifest */
    ret = xboot_program(xboot, xboot->update.offset, &xboot->update.manifest,
                        sizeof(xboot->update.manifest));
    if (ret != 0) {
        goto _exit;
    }

    /* Commit state */
    ret = xboot_state_save(xboot, &state);
    if (ret != 0) {
        goto _exit;
    }

    /* Finish update */
    mr_memset(&xboot->update, 0, sizeof(xboot->update));
    return 0;
_exit:
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_memset(digest, 0, sizeof(digest));
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    xboot->update.active = MR_FALSE;
    return ret;
}

void mr_xboot_update_abort(mr_xboot_t *xboot) {
    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));

    /* Abort update */
    mr_memset(&xboot->update, 0, sizeof(xboot->update));
}

mr_ssize_t mr_xboot_sn_read(mr_xboot_t *xboot, void *data, mr_size_t size) {
    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));
    MR_ASSERT(data != MR_NULL);

    /* Read serial number */
    if (!xboot->ops->sn_read) {
        return -MR_ENOSYS;
    }
    return xboot->ops->sn_read(xboot, data, size);
}

mr_ssize_t mr_xboot_sn_write(mr_xboot_t *xboot, const void *data,
                             mr_size_t size) {
    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));
    MR_ASSERT(data != MR_NULL);

    /* Write serial number */
    if (!xboot->ops->sn_write) {
        return -MR_ENOSYS;
    }
    return xboot->ops->sn_write(xboot, data, size);
}

mr_err_t mr_xboot_select(mr_xboot_t *xboot, mr_xboot_slot_t slot) {
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_uint8_t digest[MR_XBOOT_SHA256_SIZE];
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    mr_xboot_manifest_t manifest;
    mr_uint64_t offset, size;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));

    /* Check slot */
    mr_memset(&xboot->launch, 0, sizeof(xboot->launch));
    xboot->launch.slot = MR_XBOOT_SLOT_MAX;
    if (xboot->update.active) {
        return -MR_EBUSY;
    }
    if (slot >= MR_XBOOT_SLOT_MAX) {
        return -MR_EINVAL;
    }
    if (!xboot->ops->read) {
        return -MR_ENOSYS;
    }
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    if ((!xboot->ops->hash_begin) || (!xboot->ops->hash_update)
        || (!xboot->ops->hash_end)) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    if (!xboot->ops->verify) {
        return -MR_ENOSYS;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */

    /* Get slot */
    switch (slot) {
        case MR_XBOOT_SLOT_A: {
            offset = xboot->config.slot_a_offset;
            size = xboot->config.slot_a_size;
            break;
        }
        case MR_XBOOT_SLOT_B: {
            offset = xboot->config.slot_b_offset;
            size = xboot->config.slot_b_size;
            break;
        }
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
        case MR_XBOOT_SLOT_RECOVERY: {
            offset = xboot->config.recovery_offset;
            size = xboot->config.recovery_size;
            break;
        }
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
        default: {
            return -MR_ENOSYS;
        }
    }
    if ((slot != MR_XBOOT_SLOT_RECOVERY) && xboot->state.invalid[slot]) {
        return -MR_EPERM;
    }

    /* Read manifest */
    ret = xboot_read(xboot, offset, &manifest, sizeof(manifest));
    if (ret != 0) {
        return ret;
    }

    /* Check manifest */
    if ((manifest.product_id != xboot->config.product_id)
        || (manifest.image_size > (size - sizeof(manifest)))
        || (manifest.image_size == 0U)) {
        return -MR_EINVAL;
    }
    if ((manifest.security_version < xboot->state.security_version)
        && (slot != MR_XBOOT_SLOT_RECOVERY)) {
        return -MR_EPERM;
    }

#if defined(MR_USE_MODULE_XBOOT_FAST)
    /* Check cached manifest digest */
    ret = xboot_hash(xboot, &manifest, sizeof(manifest), digest);
    if (ret != 0) {
        return ret;
    }
    if (xboot_bytes_equal(digest, xboot->state.manifest_digest[slot],
                          sizeof(digest))) {
        xboot->launch.slot = slot;
        xboot->launch.offset = offset + sizeof(manifest);
        return 0;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_FAST) */

#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    /* Check manifest signature */
    ret = xboot_hash(xboot, &manifest,
                     sizeof(manifest) - sizeof(manifest.signature), digest);
    if (ret != 0) {
        return ret;
    }
    ret = xboot->ops->verify(xboot, manifest.key_id, digest,
                             manifest.signature);
    if (ret != 0) {
        return ret;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */

#if defined(MR_USE_MODULE_XBOOT_SHA256)
    /* Check image hash */
    ret = xboot_hash_image(xboot, offset + sizeof(manifest),
                           manifest.image_size, digest);
    if (ret != 0) {
        return ret;
    }
    if (!xboot_bytes_equal(digest, manifest.image_hash, sizeof(digest))) {
        return -MR_EINVAL;
    }
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

    /* Select slot */
    xboot->launch.offset = offset + sizeof(manifest);
    xboot->launch.slot = slot;
    return 0;
}

static mr_xboot_slot_t xboot_other_slot(mr_uint8_t active) {
    if (active == (mr_uint8_t)MR_XBOOT_SLOT_A) {
        return MR_XBOOT_SLOT_B;
    }
    return MR_XBOOT_SLOT_A;
}

static mr_err_t xboot_activate(mr_xboot_t *xboot, mr_xboot_slot_t slot) {
    mr_xboot_state_t state;

    /* Commit active slot */
    mr_memcpy(&state, &xboot->state, sizeof(state));
    state.invalid[slot] = 0U;
    state.active_slot = (mr_uint8_t)slot;
    return xboot_state_save(xboot, &state);
}

static mr_err_t xboot_start_candidate(mr_xboot_t *xboot, mr_xboot_slot_t slot,
                                      mr_bool_t commit) {
    mr_err_t ret;

    /* Select candidate image */
    ret = mr_xboot_select(xboot, slot);
    if (ret != 0) {
        return ret;
    }
    if (commit) {
        ret = xboot_activate(xboot, slot);
        if (ret != 0) {
            return ret;
        }
    }

    /* A returning jump is a failure */
    xboot->ops->jump(xboot, xboot->launch.offset);
    return -MR_EIO;
}

static mr_err_t xboot_invalidate(mr_xboot_t *xboot, mr_xboot_slot_t slot) {
    mr_xboot_state_t state;

    /* Keep A/B record on recovery */
    if (slot >= MR_XBOOT_SLOT_RECOVERY) {
        return 0;
    }
    mr_memcpy(&state, &xboot->state, sizeof(state));
    state.invalid[slot] = 1U;
    return xboot_state_save(xboot, &state);
}

static void xboot_rescue(mr_xboot_t *xboot) {
    /* Stay in the bootloader */
    mr_memset(&xboot->launch, 0, sizeof(xboot->launch));
    xboot->launch.slot = MR_XBOOT_SLOT_MAX;
}

static mr_err_t xboot_enter_recovery(mr_xboot_t *xboot) {
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    mr_err_t ret;

    /* Start recovery without A/B write */
    ret = mr_xboot_select(xboot, MR_XBOOT_SLOT_RECOVERY);
    if (ret != 0) {
        xboot_rescue(xboot);
        return 0;
    }
    xboot->ops->jump(xboot, xboot->launch.offset);
    xboot_rescue(xboot);
    return 0;
#else
    xboot_rescue(xboot);
    return 0;
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
}

static mr_err_t xboot_fallback(mr_xboot_t *xboot, mr_xboot_slot_t failed) {
    mr_xboot_slot_t other;
    mr_err_t ret;

    /* Retire failed slot */
    if (failed < MR_XBOOT_SLOT_RECOVERY) {
        ret = xboot_invalidate(xboot, failed);
        if (ret != 0) {
            return ret;
        }

        /* Try alternate slot */
        other = xboot_other_slot((mr_uint8_t)failed);
        ret = xboot_start_candidate(xboot, other, MR_TRUE);
        if (ret == -MR_EIO) {
            ret = xboot_invalidate(xboot, other);
            if (ret != 0) {
                return ret;
            }
        }
    }
    return xboot_enter_recovery(xboot);
}

static mr_err_t xboot_start_installed(mr_xboot_t *xboot) {
    mr_xboot_slot_t active, other;
    mr_err_t ret;

    /* Snapshot installed slots */
    active = (mr_xboot_slot_t)xboot->state.active_slot;
    other = xboot_other_slot(xboot->state.active_slot);

    /* Try active slot */
    ret = xboot_start_candidate(xboot, active, MR_FALSE);
    if (ret == -MR_EIO) {
        return xboot_fallback(xboot, active);
    }
    if (ret == 0) {
        return 0;
    }

    /* Try alternate slot */
    ret = xboot_start_candidate(xboot, other, MR_TRUE);
    if (ret == -MR_EIO) {
        return xboot_fallback(xboot, other);
    }
    return xboot_enter_recovery(xboot);
}

static mr_err_t xboot_start_watchdog(mr_xboot_t *xboot) {
    mr_xboot_slot_t active, other;
    mr_err_t ret;

    /* Retire active slot */
    active = (mr_xboot_slot_t)xboot->state.active_slot;
    ret = xboot_invalidate(xboot, active);
    if (ret != 0) {
        return ret;
    }

    /* Try alternate slot */
    other = xboot_other_slot((mr_uint8_t)active);
    ret = xboot_start_candidate(xboot, other, MR_TRUE);
    if (ret == -MR_EIO) {
        ret = xboot_invalidate(xboot, other);
        if (ret != 0) {
            return ret;
        }
        return xboot_enter_recovery(xboot);
    }
    if (ret != 0) {
        return xboot_enter_recovery(xboot);
    }
    return 0;
}

static mr_err_t xboot_start_update(mr_xboot_t *xboot) {
    mr_xboot_slot_t active, staged;
    mr_err_t ret;

    /* Try staged image */
    active = (mr_xboot_slot_t)xboot->state.active_slot;
    staged = xboot_other_slot(xboot->state.active_slot);
    ret = xboot_start_candidate(xboot, staged, MR_TRUE);
    if (ret == -MR_EIO) {
        return xboot_fallback(xboot, staged);
    }
    if (ret == 0) {
        return 0;
    }

    /* Retire invalid image */
    if ((ret == -MR_EINVAL) || (ret == -MR_EPERM)) {
        ret = xboot_invalidate(xboot, staged);
        if (ret != 0) {
            return ret;
        }
    }

    /* Try previous image */
    ret = xboot_start_candidate(xboot, active, MR_FALSE);
    if (ret == -MR_EIO) {
        return xboot_fallback(xboot, active);
    }
    if (ret != 0) {
        return xboot_enter_recovery(xboot);
    }
    return 0;
}

mr_err_t mr_xboot_start(mr_xboot_t *xboot) {
    mr_xboot_source_t source;
    mr_xboot_state_t state;
    mr_xboot_slot_t slot;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((xboot != MR_NULL) && MR_OBJECT_IS_INITED(xboot));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(xboot, xboot));

    /* Check operation */
    if ((!xboot->ops->source) || (!xboot->ops->jump)) {
        return -MR_ENOSYS;
    }
    if (xboot->update.active) {
        return -MR_EBUSY;
    }

    /* Select boot slot */
    source = xboot->ops->source(xboot);
    switch (source) {
        case MR_XBOOT_SOURCE_POWER_ON:
        case MR_XBOOT_SOURCE_RESTART: {
            return xboot_start_installed(xboot);
        }
        case MR_XBOOT_SOURCE_WATCHDOG: {
            return xboot_start_watchdog(xboot);
        }
        case MR_XBOOT_SOURCE_UPDATE: {
            return xboot_start_update(xboot);
        }
        case MR_XBOOT_SOURCE_ROLLBACK: {
            /* Select rollback slot */
            slot = xboot_other_slot(xboot->state.active_slot);
            ret = mr_xboot_select(xboot, slot);
            if (ret != 0) {
                return ret;
            }

            /* Commit rollback state */
            mr_memcpy(&state, &xboot->state, sizeof(state));
            state.invalid[state.active_slot] = 1U;
            state.active_slot = (mr_uint8_t)slot;
            ret = xboot_state_save(xboot, &state);
            if (ret != 0) {
                return ret;
            }

            /* Start rollback image */
            xboot->ops->jump(xboot, xboot->launch.offset);
            return xboot_fallback(xboot, slot);
        }
        case MR_XBOOT_SOURCE_RECOVERY: {
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
            return xboot_enter_recovery(xboot);
#else
            return -MR_ENOSYS;
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
        }
        case MR_XBOOT_SOURCE_RESCUE: {
            xboot_rescue(xboot);
            return 0;
        }
        default: {
            return -MR_EINVAL;
        }
    }
}

static mr_xboot_t *xboot_obj_release(mr_object_t *obj) {
    mr_xboot_t *xboot;

    /* Get xboot */
    xboot = MR_CONTAINER_OF(obj, mr_xboot_t, parent);

    /* Delete xboot */
    mr_memset(&xboot->state, 0, sizeof(xboot->state));
    mr_memset(&xboot->update, 0, sizeof(xboot->update));
    mr_memset(&xboot->launch, 0, sizeof(xboot->launch));
    xboot->launch.slot = MR_XBOOT_SLOT_MAX;
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_memset(&xboot->verify, 0, sizeof(xboot->verify));
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    xboot->ops = MR_NULL;
    xboot->priv = MR_NULL;
    return xboot;
}

static void xboot_statik_release(mr_object_t *obj) {
    /* Release xboot */
    xboot_obj_release(obj);
}

static void xboot_dynamic_release(mr_object_t *obj) {
    mr_xboot_t *xboot;

    /* Release xboot */
    xboot = xboot_obj_release(obj);

    /* Free xboot */
    mr_free(xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT) */
