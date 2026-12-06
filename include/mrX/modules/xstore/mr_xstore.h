/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#ifndef __MR_MODULE_XSTORE_H__
#define __MR_MODULE_XSTORE_H__

#include <mrX/mr_config.h>
#if defined(MR_USE_MODULE_XSTORE)
#include <mrX/kernel/mr_object.h>
#endif /* defined(MR_USE_MODULE_XSTORE) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup XStore
 * @{
 */

#if defined(MR_USE_MODULE_XSTORE)
#if !defined(MR_CFG_XSTORE_CACHE_SIZE)
/* XStore cache size configuration */
#define MR_CFG_XSTORE_CACHE_SIZE        (32U)
#endif /* !defined(MR_CFG_XSTORE_CACHE_SIZE) */

/* XStore operations type */
typedef struct mr_xstore_ops {
    mr_ssize_t (*read)(void *priv, mr_uint64_t offset, void *buf,
                       mr_size_t size);
    mr_ssize_t (*program)(void *priv, mr_uint64_t offset, const void *buf,
                          mr_size_t size);
    mr_err_t (*erase)(void *priv, mr_uint64_t offset, mr_uint64_t size);
    void (*lock)(void *priv);
    void (*unlock)(void *priv);
} mr_xstore_ops_t;

/* XStore default entry type */
typedef struct mr_xstore_default {
    const char *key;
    const void *val;
    mr_size_t len;
} mr_xstore_default_t;

/* XStore configuration type */
typedef struct mr_xstore_config {
    mr_uint64_t offset;
    mr_uint64_t size;
    mr_uint32_t sector_size;
    mr_uint32_t program_size;
    mr_uint8_t erased_value[4];
    const mr_xstore_default_t *defaults;
    mr_size_t default_count;
} mr_xstore_config_t;

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
/* XStore cache entry type */
typedef struct mr_xstore_cache_entry {
    mr_uint32_t hash;
    mr_uint32_t sec;
    mr_uint32_t off;
} mr_xstore_cache_entry_t;
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

/* XStore type */
MR_CLAZZES_EXPORT(xstore);
typedef struct mr_xstore {
    mr_object_t parent;
    mr_xstore_config_t config;
    mr_uint32_t sector_count;
    mr_uint32_t sec_hdr_size;
    mr_uint32_t trailer_size;
    mr_uint32_t gc_done_size;
    mr_uint32_t active_sector;
    mr_uint32_t active_seq;
    mr_uint32_t active_off;
    mr_bool_t active_sealed;
    mr_bool_t need_recovery;
#if defined(MR_USE_MODULE_XSTORE_NAND)
#if !defined(MR_CFG_XSTORE_PAGE_BUF_SIZE)
#define MR_CFG_XSTORE_PAGE_BUF_SIZE     (2048U)
#endif /* !defined(MR_CFG_XSTORE_PAGE_BUF_SIZE) */
    mr_uint8_t page_buf[MR_CFG_XSTORE_PAGE_BUF_SIZE];
    mr_bool_t page_packed;
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */
#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
    mr_xstore_cache_entry_t cache[MR_CFG_XSTORE_CACHE_SIZE];
    mr_bool_t cache_complete;
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */
    const mr_xstore_ops_t *ops;
    void *priv;
} mr_xstore_t;

/* XStore iterator callback type */
typedef int(mr_xstore_iter_t)(const char *key, mr_size_t val_len, void *param);

/* XStore statistics type */
typedef struct mr_xstore_stat {
    mr_uint32_t sector_count;
    mr_uint32_t sector_size;
    mr_uint32_t active_sector;
    mr_uint32_t active_seq;
    mr_uint32_t used_bytes;
    mr_uint32_t free_bytes;
    mr_uint32_t key_count;
} mr_xstore_stat_t;

/**
 * @brief This function initializes an xstore.
 *
 * @param store The xstore.
 * @param config The xstore configuration.
 * @param ops The flash operations.
 * @param priv The flash private data.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xstore_init(mr_xstore_t *store, const mr_xstore_config_t *config,
                        const mr_xstore_ops_t *ops, void *priv);

/**
 * @brief This function creates an xstore.
 *
 * @param config The xstore configuration.
 * @param ops The flash operations.
 * @param priv The flash private data.
 * @return The xstore on success, MR_NULL on failure.
 */
mr_xstore_t *mr_xstore_create(const mr_xstore_config_t *config,
                              const mr_xstore_ops_t *ops, void *priv);

/**
 * @brief This function deletes an xstore.
 *
 * @param store The xstore.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xstore_del(mr_xstore_t *store);

/**
 * @brief This function writes a value by key.
 *
 * @param store The xstore.
 * @param key The key string.
 * @param val The value(MR_NULL if len is 0).
 * @param len The value size(bytes).
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xstore_write(mr_xstore_t *store, const char *key, const void *val,
                         mr_size_t len);

/**
 * @brief This function writes a value without reclamation or recovery.
 *
 * @param store The xstore.
 * @param key The key string.
 * @param val The value(MR_NULL if len is 0).
 * @param len The value size(bytes).
 * @return 0 on success, -MR_EAGAIN if the active sector cannot fit the
 * record or recovery is needed, or another negative error code on failure.
 */
mr_err_t mr_xstore_try_write(mr_xstore_t *store, const char *key,
                             const void *val, mr_size_t len);

/**
 * @brief This function reads a value by key.
 *
 * @param store The xstore.
 * @param key The key string.
 * @param buf The buffer(MR_NULL to get value size).
 * @param size The buffer size(bytes).
 * @return The value size(bytes) on success, a negative error code on failure.
 */
mr_ssize_t mr_xstore_read(mr_xstore_t *store, const char *key, void *buf,
                          mr_size_t size);

/**
 * @brief This function removes a key-value pair.
 *
 * @param store The xstore.
 * @param key The key string.
 * @return 0 on success, a negative error code on failure.
 *
 * @note Removing an override restores its default value.
 */
mr_err_t mr_xstore_remove(mr_xstore_t *store, const char *key);

/**
 * @brief This function checks whether a key exists.
 *
 * @param store The xstore.
 * @param key The key string.
 * @return MR_TRUE if the key exists, MR_FALSE otherwise.
 */
mr_bool_t mr_xstore_exists(mr_xstore_t *store, const char *key);

/**
 * @brief This function iterates over live keys.
 *
 * @param store The xstore.
 * @param iter The iterator callback (return non-zero to stop).
 * @param param The callback parameter.
 * @return 0 on completion, the callback result on early stop, or a negative
 * error code.
 *
 * @note The callback runs under the store lock. Do not modify the store or
 * re-enter it with a non-recursive lock.
 */
mr_err_t mr_xstore_foreach(mr_xstore_t *store, mr_xstore_iter_t *iter,
                           void *param);

/**
 * @brief This function sets the default key-value table.
 *
 * @param store The xstore.
 * @param defaults The default table(MR_NULL if count is 0).
 * @param count The default entry number.
 * @return 0 on success, a negative error code on failure.
 *
 * @note The table and its data must remain valid while bound.
 */
mr_err_t mr_xstore_defaults(mr_xstore_t *store,
                            const mr_xstore_default_t *defaults,
                            mr_size_t count);

/**
 * @brief This function increases append space in one maintenance step.
 *
 * @param store The xstore.
 * @return 0 on success or when the step would not increase append space, or a
 * negative error code on failure.
 *
 * @note This function may switch to a free sector or reclaim at most one
 * sector in normal operation. If recovery is pending, it performs recovery
 * instead, which may erase multiple sectors. It runs synchronously and does
 * not reserve space for subsequent writes. Call it when space is low to
 * avoid retiring a partially used sector earlier than necessary.
 */
mr_err_t mr_xstore_gc_step(mr_xstore_t *store);

/**
 * @brief This function clears an xstore and restores defaults.
 *
 * @param store The xstore.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xstore_clear(mr_xstore_t *store);

/**
 * @brief This function gets xstore statistics.
 *
 * @param store The xstore.
 * @param stat The statistics.
 * @return 0 on success, a negative error code on failure.
 */
mr_err_t mr_xstore_stat(mr_xstore_t *store, mr_xstore_stat_t *stat);

/**
 * @brief This function gets an xstore.
 *
 * @param store The xstore.
 * @return The xstore on success, MR_NULL on failure.
 */
MR_INLINE mr_xstore_t *mr_xstore_get(mr_xstore_t *store) {
    /* Get xstore reference */
    return (mr_xstore_t *)mr_object_get((mr_object_t *)store);
}

/**
 * @brief This function puts an xstore.
 *
 * @param store The xstore.
 * @return MR_TRUE on end of life cycle, MR_FALSE otherwise.
 */
MR_INLINE mr_bool_t mr_xstore_put(mr_xstore_t *store) {
    /* Put xstore reference */
    return mr_object_put((mr_object_t *)store);
}
#endif /* defined(MR_USE_MODULE_XSTORE) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_MODULE_XSTORE_H__ */
