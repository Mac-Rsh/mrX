/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XBOOT_H__
#define __MR_MODULE_XBOOT_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XBOOT)
#include <mrX/kernel/mr_object.h>
#endif /* defined(MR_USE_MODULE_XBOOT) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Xboot
 * @{
 */

#if defined(MR_USE_MODULE_XBOOT)
struct mr_xboot;

/* Xboot cryptographic size definition */
#define MR_XBOOT_SHA256_SIZE            (32U)
#define MR_XBOOT_ECDSA_P256_SIZE        (64U)

/* Xboot source type */
typedef enum mr_xboot_source {
    MR_XBOOT_SOURCE_POWER_ON,
    MR_XBOOT_SOURCE_RESTART,
    MR_XBOOT_SOURCE_WATCHDOG,
    MR_XBOOT_SOURCE_UPDATE,
    MR_XBOOT_SOURCE_ROLLBACK,
    MR_XBOOT_SOURCE_RECOVERY,
    MR_XBOOT_SOURCE_RESCUE,
    MR_XBOOT_SOURCE_MAX,
} mr_xboot_source_t;

/* Xboot slot type */
typedef enum mr_xboot_slot {
    MR_XBOOT_SLOT_A,
    MR_XBOOT_SLOT_B,
    MR_XBOOT_SLOT_RECOVERY,
    MR_XBOOT_SLOT_MAX,
} mr_xboot_slot_t;

/* Xboot manifest type */
typedef struct mr_xboot_manifest {
    mr_uint32_t product_id;
    mr_uint32_t firmware_version;
    mr_uint32_t security_version;
    mr_uint64_t image_size;
    mr_uint8_t key_id;
    mr_uint8_t image_hash[MR_XBOOT_SHA256_SIZE];
    mr_uint8_t signature[MR_XBOOT_ECDSA_P256_SIZE];
} MR_PACKED mr_xboot_manifest_t;

/* Xboot configuration type */
typedef struct mr_xboot_config {
    mr_uint32_t product_id;
    mr_uint64_t slot_a_offset;
    mr_uint64_t slot_a_size;
    mr_uint64_t slot_b_offset;
    mr_uint64_t slot_b_size;
#if defined(MR_USE_MODULE_XBOOT_RECOVERY)
    mr_uint64_t recovery_offset;
    mr_uint64_t recovery_size;
#endif /* defined(MR_USE_MODULE_XBOOT_RECOVERY) */
    mr_uint64_t state_a_offset;
    mr_uint64_t state_b_offset;
    mr_uint64_t state_size;
} mr_xboot_config_t;

/* Xboot state type */
typedef struct mr_xboot_state {
    mr_uint32_t sequence;
    mr_uint32_t security_version;
#if defined(MR_USE_MODULE_XBOOT_FAST)
    mr_uint8_t manifest_digest[MR_XBOOT_SLOT_MAX][MR_XBOOT_SHA256_SIZE];
#endif /* defined(MR_USE_MODULE_XBOOT_FAST) */
    mr_uint8_t invalid[MR_XBOOT_SLOT_MAX];
    mr_uint8_t active_slot;
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    mr_uint8_t auth[MR_XBOOT_SHA256_SIZE];
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
} MR_PACKED mr_xboot_state_t;

/* Xboot update type */
typedef struct mr_xboot_update {
    mr_xboot_manifest_t manifest;
    mr_uint64_t offset;
    mr_uint64_t size;
    mr_uint64_t written;
    mr_xboot_slot_t slot;
    mr_bool_t active;
} mr_xboot_update_t;

/* Xboot launch type */
typedef struct mr_xboot_launch {
    mr_xboot_slot_t slot;
    mr_uint64_t offset;
} mr_xboot_launch_t;

#if defined(MR_USE_MODULE_XBOOT_SHA256)
/* Xboot verification type */
typedef struct mr_xboot_verify {
#if !defined(MR_CFG_XBOOT_VERIFY_BUFFER_SIZE)
#define MR_CFG_XBOOT_VERIFY_BUFFER_SIZE (256U)
#endif /* !defined(MR_CFG_XBOOT_VERIFY_BUFFER_SIZE) */
    mr_uint8_t buffer[MR_CFG_XBOOT_VERIFY_BUFFER_SIZE];
} mr_xboot_verify_t;
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */

/* Xboot operation type */
typedef struct mr_xboot_ops {
    mr_int64_t (*read)(struct mr_xboot *xboot, mr_uint64_t offset, void *data,
                       mr_uint64_t size);
    mr_int64_t (*program)(struct mr_xboot *xboot, mr_uint64_t offset,
                          const void *data, mr_uint64_t size);
    mr_err_t (*erase)(struct mr_xboot *xboot, mr_uint64_t offset,
                      mr_uint64_t size);
    mr_ssize_t (*sn_read)(struct mr_xboot *xboot, void *data, mr_size_t size);
    mr_ssize_t (*sn_write)(struct mr_xboot *xboot, const void *data,
                           mr_size_t size);
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_err_t (*hash_begin)(struct mr_xboot *xboot);
    mr_err_t (*hash_update)(struct mr_xboot *xboot, const void *data,
                            mr_size_t size);
    mr_err_t (*hash_end)(struct mr_xboot *xboot,
                         mr_uint8_t digest[MR_XBOOT_SHA256_SIZE]);
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
#if defined(MR_USE_MODULE_XBOOT_AUTH)
    mr_err_t (*auth)(struct mr_xboot *xboot, const void *data, mr_size_t size,
                     mr_uint8_t auth[MR_XBOOT_SHA256_SIZE]);
#endif /* defined(MR_USE_MODULE_XBOOT_AUTH) */
#if defined(MR_USE_MODULE_XBOOT_ECDSA_P256)
    mr_err_t (*verify)(struct mr_xboot *xboot, mr_uint8_t key_id,
                       const mr_uint8_t digest[MR_XBOOT_SHA256_SIZE],
                       const mr_uint8_t signature[MR_XBOOT_ECDSA_P256_SIZE]);
#endif /* defined(MR_USE_MODULE_XBOOT_ECDSA_P256) */
    mr_xboot_source_t (*source)(struct mr_xboot *xboot);
    mr_err_t (*rollback_read)(struct mr_xboot *xboot, mr_uint32_t *version);
    mr_err_t (*rollback_update)(struct mr_xboot *xboot, mr_uint32_t version);
    mr_err_t (*jump)(struct mr_xboot *xboot, mr_uint64_t offset);
} mr_xboot_ops_t;

/* Xboot object type */
MR_CLAZZES_EXPORT(xboot);
typedef struct mr_xboot {
    mr_object_t parent;
    mr_xboot_config_t config;
    mr_xboot_state_t state;
    mr_xboot_update_t update;
    mr_xboot_launch_t launch;
#if defined(MR_USE_MODULE_XBOOT_SHA256)
    mr_xboot_verify_t verify;
#endif /* defined(MR_USE_MODULE_XBOOT_SHA256) */
    const mr_xboot_ops_t *ops;
    void *priv;
} mr_xboot_t;

/**
 * @brief This function initializes an xboot object.
 *
 * @param xboot The xboot object.
 * @param config The xboot configuration.
 * @param ops The platform operations.
 * @param priv The platform private data.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xboot_init(mr_xboot_t *xboot, const mr_xboot_config_t *config,
                       const mr_xboot_ops_t *ops, void *priv);

/**
 * @brief This function creates an xboot object.
 *
 * @param config The xboot configuration.
 * @param ops The platform operations.
 * @param priv The platform private data.
 * @return The xboot object on success, MR_NULL on failure.
 */
mr_xboot_t *mr_xboot_create(const mr_xboot_config_t *config,
                            const mr_xboot_ops_t *ops, void *priv);

/**
 * @brief This function deletes an xboot object.
 *
 * @param xboot The xboot object.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xboot_del(mr_xboot_t *xboot);

/**
 * @brief This function begins an update.
 *
 * @param xboot The xboot object.
 * @param manifest The firmware manifest.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xboot_update_begin(mr_xboot_t *xboot,
                               mr_xboot_manifest_t *manifest);

/**
 * @brief This function writes the next sequential firmware chunk.
 *
 * @param xboot The xboot object.
 * @param data The firmware bytes.
 * @param size The firmware byte count.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xboot_update_write(mr_xboot_t *xboot, const void *data,
                               mr_size_t size);

/**
 * @brief This function verifies and commits the current update.
 *
 * @param xboot The xboot object.
 * @return 0 on success, a negative error code on failure.
 *
 * @note A successful update becomes the active APP slot.
 */
mr_err_t mr_xboot_update_end(mr_xboot_t *xboot);

/**
 * @brief This function aborts the current update.
 *
 * @param xboot The xboot object.
 */
void mr_xboot_update_abort(mr_xboot_t *xboot);

/**
 * @brief This function reads the device SN.
 *
 * @param xboot The xboot object.
 * @param data The SN buffer.
 * @param size The buffer size.
 * @return The number of bytes read on success, a negative error code on
 * failure.
 */
mr_ssize_t mr_xboot_sn_read(mr_xboot_t *xboot, void *data, mr_size_t size);

/**
 * @brief This function writes the device SN.
 *
 * @param xboot The xboot object.
 * @param data The SN data.
 * @param size The SN byte count.
 * @return The number of bytes written on success, a negative error code on
 * failure.
 */
mr_ssize_t mr_xboot_sn_write(mr_xboot_t *xboot, const void *data,
                             mr_size_t size);

/**
 * @brief This function selects and prepares a boot slot.
 *
 * @param xboot The xboot object.
 * @param slot The boot slot.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xboot_select(mr_xboot_t *xboot, mr_xboot_slot_t slot);

/**
 * @brief This function starts xboot according to the current source and state.
 *
 * @param xboot The xboot object.
 * @return 0 on success, a negative error code on failure.
 *
 * @note A return from jump is a failed boot. An APP failure is retired and
 * the search continues with the other APP, then recovery, then rescue.
 * Watchdog retires the active APP before that search. An update source tries
 * the inactive APP first and keeps the old APP when that image does not
 * verify. Rescue, and a recovery boot, do not rewrite the A/B record.
 */
mr_err_t mr_xboot_start(mr_xboot_t *xboot);

/**
 * @brief This function gets an xboot object.
 *
 * @param xboot The xboot object.
 * @return The xboot object on success, MR_NULL on failure.
 */
MR_INLINE mr_xboot_t *mr_xboot_get(mr_xboot_t *xboot) {
    /* Get xboot reference */
    return (mr_xboot_t *)mr_object_get((mr_object_t *)xboot);
}

/**
 * @brief This function puts an xboot object.
 *
 * @param xboot The xboot object.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xboot_put(mr_xboot_t *xboot) {
    /* Put xboot reference */
    return mr_object_put((mr_object_t *)xboot);
}
#endif /* defined(MR_USE_MODULE_XBOOT) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XBOOT_H__ */
