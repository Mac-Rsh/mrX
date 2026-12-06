/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xstore/mr_xstore.h>
#if defined(MR_USE_MODULE_XSTORE)
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>

/* XStore clazzes(static & dynamic) */
static void xstore_statik_release(mr_object_t *obj);
static void xstore_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xstore, xstore_statik_release, xstore_dynamic_release,
                  MR_NULL);

/* XStore key length configuration */
#if !defined(MR_CFG_XSTORE_KEY_MAX)
#define MR_CFG_XSTORE_KEY_MAX           (64U)
#endif /* !defined(MR_CFG_XSTORE_KEY_MAX) */

/* Flash program size limits */
#define XSTORE_NOR_PROG_SIZE_MAX        (64U)
#if defined(MR_USE_MODULE_XSTORE_NAND)
#if (MR_CFG_XSTORE_PAGE_BUF_SIZE < 512U)
#error "MR_CFG_XSTORE_PAGE_BUF_SIZE must be at least 512 bytes"
#endif /* XStore page buffer configuration */
#define XSTORE_PROG_SIZE_MAX            (MR_CFG_XSTORE_PAGE_BUF_SIZE)
#else
#define XSTORE_PROG_SIZE_MAX            (XSTORE_NOR_PROG_SIZE_MAX)
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

/* XStore chunk size configuration */
#if !defined(MR_CFG_XSTORE_CHUNK_SIZE)
#define MR_CFG_XSTORE_CHUNK_SIZE        (64U)
#endif /* !defined(MR_CFG_XSTORE_CHUNK_SIZE) */
#if (MR_CFG_XSTORE_CHUNK_SIZE < XSTORE_NOR_PROG_SIZE_MAX)
#error "MR_CFG_XSTORE_CHUNK_SIZE must be at least 64 bytes"
#endif /* (MR_CFG_XSTORE_CHUNK_SIZE < XSTORE_NOR_PROG_SIZE_MAX) */

/* On-flash format v1 */
#define XSTORE_SECTOR_MAGIC             (0x58535452U)
#define XSTORE_REC_MAGIC                (0x58524543U)
#define XSTORE_COMMIT_MAGIC             (0x434d4954U)
#define XSTORE_FORMAT_VERSION           (1U)
#define XSTORE_SEC_HDR_RAW_SIZE         (16U)
#define XSTORE_REC_HDR_RAW_SIZE         (12U)
#define XSTORE_TRAILER_RAW_SIZE         (8U)

/* Record flags */
#define XSTORE_REC_FLAG_DELETE          (1U << 0)
#define XSTORE_REC_FLAG_GC_DONE         (1U << 1)

/* Corrupt record result */
#define XSTORE_REC_PARSE_CORRUPT        (2)

/* Stack limit for sector sorting */
#define XSTORE_SECTOR_ORDER_CACHE       (16U)

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
/* Reserved cache hashes */
#define XSTORE_CACHE_EMPTY              (0U)
#define XSTORE_CACHE_TOMBSTONE          (MR_UINT32_MAX)
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

/* XStore sector summary type */
typedef struct xstore_sec_summary {
    mr_uint32_t valid_cnt;
    mr_uint32_t oldest_sec;
    mr_uint32_t newest_sec;
    mr_uint32_t newest_seq;
    mr_uint32_t free_sec;
    mr_bool_t has_free;
} xstore_sec_summary_t;

/* XStore sector order entry type */
typedef struct xstore_sec_entry {
    mr_uint32_t sec;
    mr_uint32_t seq;
} xstore_sec_entry_t;

/* XStore record type */
typedef struct xstore_rec {
    mr_uint32_t sec;
    mr_uint32_t off;
    mr_uint32_t val_off;
    mr_uint32_t total_size;
    mr_uint16_t key_len;
    mr_uint16_t val_len;
    mr_uint8_t flags;
} xstore_rec_t;

/* XStore record writer type */
typedef struct xstore_writer {
    const mr_xstore_t *store;
    mr_uint8_t *buf;
    mr_uint64_t write_off;
    mr_uint32_t cap;
    mr_uint32_t used;
    mr_uint32_t crc;
} xstore_writer_t;

/* XStore live-record walk callback type */
typedef int(xstore_live_cb_t)(const char *key, mr_size_t val_len,
                              mr_uint32_t rec_size, mr_bool_t is_default,
                              void *param);

/* CRC32 nibble table */
static const mr_uint32_t __xstore_crc32_nibble[16] = {
    0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU,
    0x76DC4190U, 0x6B6B51F4U, 0x4DB26158U, 0x5005713CU,
    0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
    0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU,
};

static mr_err_t xstore_io_read(const mr_xstore_t *store, mr_uint64_t rel_off,
                               void *buf, mr_size_t size) {
    mr_uint64_t offset;
    mr_ssize_t ret;

    /* Check size */
    if (size == 0U) {
        return 0;
    }

    /* Read flash */
    offset = store->config.offset + rel_off;
    ret = store->ops->read(store->priv, offset, buf, size);
    if (ret != (mr_ssize_t)size) {
        return -MR_EIO;
    }
    return 0;
}

MR_INLINE mr_uint64_t xstore_sec_base(const mr_xstore_t *store,
                                      mr_uint32_t sec) {
    /* Calculate sector offset */
    return (mr_uint64_t)sec * (mr_uint64_t)store->config.sector_size;
}

MR_INLINE mr_uint32_t xstore_get_le32(const mr_uint8_t *buf) {
    /* Decode little-endian word */
    return ((mr_uint32_t)buf[0]) | ((mr_uint32_t)buf[1] << 8)
         | ((mr_uint32_t)buf[2] << 16) | ((mr_uint32_t)buf[3] << 24);
}

static mr_uint32_t xstore_crc32_update(mr_uint32_t crc, const void *data,
                                       mr_size_t len) {
    const mr_uint8_t *p;
    mr_size_t i;

    /* Update CRC by nibbles */
    p = (const mr_uint8_t *)data;
    for (i = 0U; i < len; i++) {
        crc = __xstore_crc32_nibble[(crc ^ p[i]) & 0x0FU] ^ (crc >> 4);
        crc = __xstore_crc32_nibble[(crc ^ (p[i] >> 4)) & 0x0FU] ^ (crc >> 4);
    }
    return crc;
}

MR_INLINE mr_uint32_t xstore_crc32(const void *data, mr_size_t len) {
    /* Calculate CRC32 */
    return ~xstore_crc32_update(0xFFFFFFFFU, data, len);
}

static mr_err_t xstore_sec_read_hdr(const mr_xstore_t *store, mr_uint32_t sec,
                                    mr_uint32_t *seq, mr_bool_t *valid) {
    mr_uint8_t raw[XSTORE_SEC_HDR_RAW_SIZE];
    mr_uint32_t stored_crc, calc_crc;
    mr_uint32_t magic, s, ver_flags;
    mr_err_t ret;

    /* Init result */
    *valid = MR_FALSE;
    if (seq) {
        *seq = 0U;
    }

    /* Read sector header */
    ret = xstore_io_read(store, xstore_sec_base(store, sec), raw, sizeof(raw));
    if (ret != 0) {
        return ret;
    }

    /* Parse sector header */
    stored_crc = xstore_get_le32(&raw[12]);
    ver_flags = xstore_get_le32(&raw[8]);
    magic = xstore_get_le32(&raw[0]);
    s = xstore_get_le32(&raw[4]);

    /* Check sector header */
    if (((ver_flags & 0xFFFFU) != XSTORE_FORMAT_VERSION)
        || (magic != XSTORE_SECTOR_MAGIC) || (s == 0U)) {
        return 0;
    }

    /* Check header CRC */
    calc_crc = xstore_crc32(raw, 12U);
    if (calc_crc != stored_crc) {
        return 0;
    }

    /* Set sector sequence */
    if (seq) {
        *seq = s;
    }
    *valid = MR_TRUE;
    return 0;
}

static mr_bool_t xstore_buf_is_erased(const mr_uint8_t *buf,
                                      mr_uint64_t abs_off, mr_size_t len,
                                      const mr_uint8_t erased_val[4]) {
    mr_size_t i;

    /* Check erased pattern */
    for (i = 0U; i < len; i++) {
        if (buf[i] != erased_val[(abs_off + (mr_uint64_t)i) & 3ULL]) {
            return MR_FALSE;
        }
    }
    return MR_TRUE;
}

MR_INLINE mr_uint16_t xstore_get_le16(const mr_uint8_t *buf) {
    /* Decode little-endian halfword */
    return (mr_uint16_t)(((mr_uint16_t)buf[0]) | ((mr_uint16_t)buf[1] << 8));
}

MR_INLINE mr_uint32_t xstore_align_up(mr_uint32_t val, mr_uint32_t align) {
    /* Align to program unit */
    return (val + (align - 1U)) & ~(align - 1U);
}

static mr_uint32_t xstore_rec_calc_size(const mr_xstore_t *store,
                                        mr_uint16_t key_len,
                                        mr_uint16_t val_len) {
    mr_uint32_t body_size, prog;

    /* Calculate raw body size */
    body_size = XSTORE_REC_HDR_RAW_SIZE + (mr_uint32_t)key_len
              + (mr_uint32_t)val_len;
    prog = store->config.program_size;
#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        return xstore_align_up(body_size + XSTORE_TRAILER_RAW_SIZE, prog);
    }
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

    /* Reserve separate commit trailer */
    return xstore_align_up(body_size, prog) + store->trailer_size;
}

MR_INLINE mr_uint32_t xstore_rec_trailer_off(const mr_xstore_t *store,
                                             mr_uint32_t total_size) {
#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        return total_size - XSTORE_TRAILER_RAW_SIZE;
    }
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */
    return total_size - store->trailer_size;
}

/* A return of 0 ends the scan. A bad CRC leaves a known span so the caller
 * can skip the record. With a key filter, only matches need full CRC checks. */
static int xstore_rec_parse(const mr_xstore_t *store, mr_uint32_t sec,
                            mr_uint32_t off, xstore_rec_t *rec,
                            mr_bool_t *is_erased, char *key_out,
                            const char *filter_key, mr_uint16_t filter_klen,
                            mr_bool_t *key_matched) {
    mr_uint64_t base, rec_off, abs_off, payload_off;
    mr_uint8_t trailer[XSTORE_TRAILER_RAW_SIZE];
    mr_uint32_t magic, stored_crc, commit_magic;
    mr_uint8_t buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint32_t crc, payload_len, pos, chunk;
    mr_uint8_t hdr[XSTORE_REC_HDR_RAW_SIZE];
    mr_uint32_t sector_size, remaining;
    mr_uint32_t trailer_off, total;
    mr_uint16_t key_len, val_len;
    mr_uint32_t copy_len;
    mr_uint8_t flags;
    mr_err_t ret;

    /* Init optional outputs */
    if (is_erased) {
        *is_erased = MR_FALSE;
    }
    if (key_matched) {
        *key_matched = MR_FALSE;
    }

    /* Check record range */
    sector_size = store->config.sector_size;
    if ((off >= sector_size)
        || ((sector_size - off) < XSTORE_REC_HDR_RAW_SIZE)) {
        return 0;
    }
    remaining = sector_size - off;

    /* Read record header */
    base = xstore_sec_base(store, sec);
    rec_off = base + off;
    ret = xstore_io_read(store, rec_off, hdr, sizeof(hdr));
    if (ret != 0) {
        return ret;
    }

    /* Check erased header */
    abs_off = store->config.offset + rec_off;
    if (xstore_buf_is_erased(hdr, abs_off, sizeof(hdr),
                             store->config.erased_value)
        == MR_TRUE) {
        if (is_erased) {
            *is_erased = MR_TRUE;
        }
        return 0;
    }

    /* Parse record header */
    key_len = xstore_get_le16(&hdr[4]);
    val_len = xstore_get_le16(&hdr[6]);
    magic = xstore_get_le32(&hdr[0]);
    flags = hdr[8];

    /* Check record header */
    if ((magic != XSTORE_REC_MAGIC) || (hdr[9] != 0U) || (hdr[10] != 0U)
        || (hdr[11] != 0U)) {
        return 0;
    }

    /* Check record shape */
    if (flags == XSTORE_REC_FLAG_GC_DONE) {
        if ((key_len != 0U) || (val_len != 0U)) {
            return 0;
        }
    } else if (flags == XSTORE_REC_FLAG_DELETE) {
        if ((key_len == 0U) || (key_len > MR_CFG_XSTORE_KEY_MAX)
            || (val_len != 0U)) {
            return 0;
        }
    } else if (flags == 0U) {
        if ((key_len == 0U) || (key_len > MR_CFG_XSTORE_KEY_MAX)) {
            return 0;
        }
    } else {
        return 0;
    }

    /* Calculate record size */
    payload_len = (mr_uint32_t)key_len + (mr_uint32_t)val_len;
    total = xstore_rec_calc_size(store, key_len, val_len);
    if (total > remaining) {
        return 0;
    }
    trailer_off = xstore_rec_trailer_off(store, total);

    /* Read commit trailer */
    ret = xstore_io_read(store, rec_off + trailer_off, trailer,
                         sizeof(trailer));
    if (ret != 0) {
        return ret;
    }

    /* Check commit trailer */
    commit_magic = xstore_get_le32(&trailer[4]);
    stored_crc = xstore_get_le32(&trailer[0]);
    if (commit_magic != XSTORE_COMMIT_MAGIC) {
        return 0;
    }

    /* Verify record payload */
    payload_off = rec_off + XSTORE_REC_HDR_RAW_SIZE;
    if (filter_key) {
        if ((flags == XSTORE_REC_FLAG_GC_DONE) || (key_len != filter_klen)) {
            rec->total_size = total;
            rec->flags = flags;
            return 1;
        }

        /* Match key */
        crc = xstore_crc32_update(0xFFFFFFFFU, hdr, sizeof(hdr));
        for (pos = 0U; pos < (mr_uint32_t)key_len; pos += chunk) {
            chunk = (mr_uint32_t)key_len - pos;
            if (chunk > (mr_uint32_t)sizeof(buf)) {
                chunk = (mr_uint32_t)sizeof(buf);
            }
            ret = xstore_io_read(store, payload_off + pos, buf, chunk);
            if (ret != 0) {
                return ret;
            }
            if (mr_memcmp(buf, filter_key + pos, chunk) != 0) {
                rec->total_size = total;
                rec->flags = flags;
                return 1;
            }
            crc = xstore_crc32_update(crc, buf, chunk);
        }

        /* Verify matched record CRC */
        for (pos = (mr_uint32_t)key_len; pos < payload_len; pos += chunk) {
            chunk = payload_len - pos;
            if (chunk > (mr_uint32_t)sizeof(buf)) {
                chunk = (mr_uint32_t)sizeof(buf);
            }
            ret = xstore_io_read(store, payload_off + pos, buf, chunk);
            if (ret != 0) {
                return ret;
            }
            crc = xstore_crc32_update(crc, buf, chunk);
        }
        if ((~crc) != stored_crc) {
            rec->total_size = total;
            return XSTORE_REC_PARSE_CORRUPT;
        }
        if (key_matched) {
            *key_matched = MR_TRUE;
        }
    } else {
        /* Read key and verify CRC */
        crc = xstore_crc32_update(0xFFFFFFFFU, hdr, sizeof(hdr));
        for (pos = 0U; pos < payload_len; pos += chunk) {
            chunk = payload_len - pos;
            if (chunk > (mr_uint32_t)sizeof(buf)) {
                chunk = (mr_uint32_t)sizeof(buf);
            }

            /* Read payload chunk */
            ret = xstore_io_read(store, payload_off + pos, buf, chunk);
            if (ret != 0) {
                return ret;
            }

            /* Copy key bytes if requested */
            if (key_out && (pos < (mr_uint32_t)key_len)) {
                copy_len = (mr_uint32_t)key_len - pos;
                if (copy_len > chunk) {
                    copy_len = chunk;
                }
                mr_memcpy(key_out + pos, buf, copy_len);
            }

            crc = xstore_crc32_update(crc, buf, chunk);
        }
        if ((~crc) != stored_crc) {
            rec->total_size = total;
            return XSTORE_REC_PARSE_CORRUPT;
        }
    }

    /* Set record descriptor */
    rec->val_off = off + XSTORE_REC_HDR_RAW_SIZE + (mr_uint32_t)key_len;
    rec->total_size = total;
    rec->key_len = key_len;
    rec->val_len = val_len;
    rec->flags = flags;
    rec->off = off;
    rec->sec = sec;
    return 1;
}

static mr_err_t xstore_validate_defaults(const mr_xstore_default_t *defaults,
                                         mr_size_t count) {
    mr_size_t klen, i, j;

    /* Check default table */
    if (count == 0U) {
        return 0;
    }
    if (!defaults) {
        return -MR_EINVAL;
    }

    /* Check default entries */
    for (i = 0U; i < count; i++) {
        /* Check default key */
        if (!defaults[i].key) {
            return -MR_EINVAL;
        }
        klen = mr_strlen(defaults[i].key);
        if (klen == 0U) {
            return -MR_EINVAL;
        }
        if (klen > MR_CFG_XSTORE_KEY_MAX) {
            return -MR_ENAMETOOLONG;
        }

        /* Check default value */
        if ((defaults[i].len > 0U) && (!defaults[i].val)) {
            return -MR_EINVAL;
        }
        if (defaults[i].len > MR_UINT16_MAX) {
            return -MR_ERANGE;
        }

        /* Reject duplicate default keys */
        for (j = 0U; j < i; j++) {
            if ((mr_strlen(defaults[j].key) == klen)
                && (mr_memcmp(defaults[j].key, defaults[i].key, klen) == 0)) {
                return -MR_EINVAL;
            }
        }
    }
    return 0;
}

MR_INLINE mr_bool_t xstore_is_pow2(mr_uint32_t val) {
    /* Check power of two */
    return (val != 0U) && ((val & (val - 1U)) == 0U);
}

static mr_err_t xstore_validate_config(const mr_xstore_config_t *config) {
    mr_uint32_t sec_hdr_size, trailer_size;
    mr_uint64_t sector_count, total_usable;
    mr_uint32_t rec_size, gc_done_size;
    mr_uint32_t prog;

    /* Check program size */
    prog = config->program_size;
    if ((prog > XSTORE_PROG_SIZE_MAX) || (!xstore_is_pow2(prog))) {
        return -MR_EINVAL;
    }

    /* Check sector size */
    if (((config->sector_size % prog) != 0U) || (config->sector_size == 0U)) {
        return -MR_EINVAL;
    }

    /* Check partition size */
    if ((config->size < ((mr_uint64_t)config->sector_size * 2ULL))
        || ((config->size % (mr_uint64_t)config->sector_size) != 0ULL)) {
        return -MR_EINVAL;
    }

    /* Calculate record size */
    sec_hdr_size = xstore_align_up(XSTORE_SEC_HDR_RAW_SIZE, prog);
    rec_size = XSTORE_REC_HDR_RAW_SIZE + 1U;
    gc_done_size = XSTORE_REC_HDR_RAW_SIZE;
#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (prog > XSTORE_NOR_PROG_SIZE_MAX) {
        /* Include trailer in the last page */
        rec_size += XSTORE_TRAILER_RAW_SIZE;
        gc_done_size += XSTORE_TRAILER_RAW_SIZE;
        rec_size = xstore_align_up(rec_size, prog);
        gc_done_size = xstore_align_up(gc_done_size, prog);
    } else
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */
    {
        /* Reserve separate commit trailer */
        trailer_size = xstore_align_up(XSTORE_TRAILER_RAW_SIZE, prog);
        rec_size = xstore_align_up(rec_size, prog) + trailer_size;
        gc_done_size = xstore_align_up(gc_done_size, prog) + trailer_size;
    }

    /* Check sector capacity */
    if (config->sector_size < (sec_hdr_size + rec_size + gc_done_size)) {
        return -MR_EINVAL;
    }

    /* Check 32-bit storage bounds */
    sector_count = config->size / (mr_uint64_t)config->sector_size;
    total_usable
        = (mr_uint64_t)(config->sector_size - sec_hdr_size - gc_done_size)
        * (sector_count - 1ULL);
    if ((sector_count > MR_UINT32_MAX) || (total_usable > MR_UINT32_MAX)) {
        return -MR_EINVAL;
    }

    /* Check defaults */
    return xstore_validate_defaults(config->defaults, config->default_count);
}

static mr_err_t xstore_range_is_erased(const mr_xstore_t *store,
                                       mr_uint64_t rel_off, mr_uint32_t len,
                                       mr_bool_t *erased) {
    mr_uint8_t buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint64_t chunk_off, abs_off;
    mr_uint32_t pos, chunk;
    mr_err_t ret;

    /* Check erased range */
    for (pos = 0U; pos < len; pos += chunk) {
        /* Calculate chunk size */
        chunk = len - pos;
        if (chunk > (mr_uint32_t)sizeof(buf)) {
            chunk = (mr_uint32_t)sizeof(buf);
        }

        /* Read chunk */
        chunk_off = rel_off + pos;
        ret = xstore_io_read(store, chunk_off, buf, chunk);
        if (ret != 0) {
            return ret;
        }

        /* Check erased pattern */
        abs_off = store->config.offset + chunk_off;
        if (xstore_buf_is_erased(buf, abs_off, chunk,
                                 store->config.erased_value)
            == MR_FALSE) {
            *erased = MR_FALSE;
            return 0;
        }
    }

    /* Set erased result */
    *erased = MR_TRUE;
    return 0;
}

static mr_err_t xstore_io_erase_sec(const mr_xstore_t *store, mr_uint32_t sec) {
    mr_uint64_t offset;

    /* Erase flash sector */
    offset = store->config.offset + xstore_sec_base(store, sec);
    return store->ops->erase(store->priv, offset,
                             (mr_uint64_t)store->config.sector_size);
}

static mr_err_t xstore_scan_sectors(const mr_xstore_t *store,
                                    xstore_sec_summary_t *summary) {
    mr_uint32_t min_seq, max_seq, seq, s;
    mr_bool_t valid;
    mr_err_t ret;

    /* Scan sectors */
    mr_memset(summary, 0, sizeof(*summary));
    min_seq = 0U;
    max_seq = 0U;
    for (s = 0U; s < store->sector_count; s++) {
        /* Read sector header */
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }
        if (valid) {
            /* Track sector sequence */
            if ((seq < min_seq) || (summary->valid_cnt == 0U)) {
                min_seq = seq;
                summary->oldest_sec = s;
            }
            if ((seq > max_seq) || (summary->valid_cnt == 0U)) {
                max_seq = seq;
                summary->newest_sec = s;
                summary->newest_seq = seq;
            }
            summary->valid_cnt++;
        } else if (!summary->has_free) {
            /* Save first free sector */
            summary->has_free = MR_TRUE;
            summary->free_sec = s;
        }
    }
    return 0;
}

static mr_err_t xstore_sec_has_gc_done(const mr_xstore_t *store,
                                       mr_uint32_t sec, mr_bool_t *has_done) {
    xstore_rec_t rec;
    mr_uint32_t off;
    int res;

    /* Find GC commit */
    *has_done = MR_FALSE;
    off = store->sec_hdr_size;
    while (off < store->config.sector_size) {
        /* Parse record */
        res = xstore_rec_parse(store, sec, off, &rec, MR_NULL, MR_NULL, MR_NULL,
                               0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            off += rec.total_size;
            continue;
        }

        /* Check GC commit */
        if (rec.flags == XSTORE_REC_FLAG_GC_DONE) {
            *has_done = MR_TRUE;
            return 0;
        }
        off += rec.total_size;
    }
    return 0;
}

MR_INLINE void xstore_put_le32(mr_uint8_t *buf, mr_uint32_t val) {
    /* Encode little-endian word */
    buf[0] = (mr_uint8_t)(val & 0xFFU);
    buf[1] = (mr_uint8_t)((val >> 8) & 0xFFU);
    buf[2] = (mr_uint8_t)((val >> 16) & 0xFFU);
    buf[3] = (mr_uint8_t)((val >> 24) & 0xFFU);
}

static mr_err_t xstore_io_program(const mr_xstore_t *store, mr_uint64_t rel_off,
                                  const void *buf, mr_size_t size) {
    mr_ssize_t ret;

    /* Check size */
    if (size == 0U) {
        return 0;
    }

    /* Program flash */
    ret = store->ops->program(store->priv, store->config.offset + rel_off, buf,
                              size);
    if (ret != (mr_ssize_t)size) {
        return -MR_EIO;
    }
    return 0;
}

static mr_err_t xstore_sec_write_hdr(mr_xstore_t *store, mr_uint32_t sec,
                                     mr_uint32_t seq) {
    mr_uint8_t stack_buf[XSTORE_NOR_PROG_SIZE_MAX];
    mr_uint32_t crc;
    mr_uint8_t *buf;

    /* Select write buffer */
    buf = stack_buf;
#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        buf = store->page_buf;
    }
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

    /* Build sector header */
    mr_memset(buf, 0, store->sec_hdr_size);
    xstore_put_le32(&buf[0], XSTORE_SECTOR_MAGIC);
    xstore_put_le32(&buf[4], seq);
    xstore_put_le32(&buf[8], XSTORE_FORMAT_VERSION);

    /* Calculate header CRC */
    crc = xstore_crc32(buf, 12U);
    xstore_put_le32(&buf[12], crc);

    /* Write sector header */
    return xstore_io_program(store, xstore_sec_base(store, sec), buf,
                             store->sec_hdr_size);
}

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
static void xstore_cache_reset(mr_xstore_t *store, mr_bool_t complete) {
    /* Reset cache */
    mr_memset(store->cache, 0, sizeof(store->cache));
    store->cache_complete = complete;
}
#else
static void xstore_cache_reset(mr_xstore_t *store, mr_bool_t complete) {
    /* Ignore disabled cache */
    MR_IGNORE(store);
    MR_IGNORE(complete);
}
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

static mr_err_t xstore_sec_scan_tail(const mr_xstore_t *store, mr_uint32_t sec,
                                     mr_uint32_t *end_off,
                                     mr_bool_t *torn_tail) {
    mr_bool_t is_erased;
    xstore_rec_t rec;
    mr_uint32_t off;
    int res;

    /* Scan sector records */
    *torn_tail = MR_FALSE;
    off = store->sec_hdr_size;
    while (off < store->config.sector_size) {
        /* Parse record */
        res = xstore_rec_parse(store, sec, off, &rec, &is_erased, MR_NULL,
                               MR_NULL, 0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }

        /* Check torn tail */
        if (res == 0) {
            if (is_erased == MR_FALSE) {
                *torn_tail = MR_TRUE;
            }
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            *torn_tail = MR_TRUE;
        }
        off += rec.total_size;
    }

    /* Set tail offset */
    *end_off = off;
    return 0;
}

static mr_err_t xstore_sort_sectors(const mr_xstore_t *store,
                                    xstore_sec_entry_t *entries,
                                    mr_uint32_t *count, mr_bool_t desc) {
    mr_uint32_t seq, s, n, i;
    mr_bool_t valid;
    mr_err_t ret;

    /* Sort valid sectors */
    n = 0U;
    for (s = 0U; s < store->sector_count; s++) {
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }
        if (!valid) {
            continue;
        }

        /* Insert sector entry in sorted order */
        i = n;
        while ((i > 0U)
               && (desc ? (entries[i - 1U].seq < seq)
                        : (entries[i - 1U].seq > seq))) {
            entries[i] = entries[i - 1U];
            i--;
        }
        entries[i].sec = s;
        entries[i].seq = seq;
        n++;
    }

    *count = n;
    return 0;
}

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
static mr_uint32_t xstore_key_hash(const char *key, mr_uint16_t key_len) {
    mr_uint32_t h;
    mr_uint16_t i;

    /* Calculate key hash */
    h = 2166136261U;
    for (i = 0U; i < key_len; i++) {
        h ^= (mr_uint8_t)key[i];
        h *= 16777619U;
    }

    /* Reserve sentinel hashes */
    if (h == XSTORE_CACHE_EMPTY) {
        h = 1U;
    } else if (h == XSTORE_CACHE_TOMBSTONE) {
        h = XSTORE_CACHE_TOMBSTONE - 1U;
    }
    return h;
}

static int xstore_cache_check_mismatch(const mr_xstore_t *store,
                                       mr_uint32_t sec, mr_uint32_t off,
                                       const char *key, mr_uint16_t key_len,
                                       mr_bool_t verify_crc, char *key_buf) {
    xstore_rec_t rec;
    int res;

    /* Cache updates only compare keys */
    if (!verify_crc) {
        return 0;
    }

    /* A collision must be a valid record with the cached hash. */
    res = xstore_rec_parse(store, sec, off, &rec, MR_NULL, key_buf, MR_NULL,
                           0U, MR_NULL);
    if (res < 0) {
        return res;
    }
    if ((res == 1) && (rec.flags == 0U)
        && (xstore_key_hash(key_buf, rec.key_len)
            == xstore_key_hash(key, key_len))) {
        return 0;
    }
    return XSTORE_REC_PARSE_CORRUPT;
}

static int xstore_rec_read_cached(const mr_xstore_t *store, mr_uint32_t sec,
                                  mr_uint32_t off, const char *key,
                                  mr_uint16_t key_len, xstore_rec_t *rec,
                                  mr_bool_t verify_crc, void *val_buf,
                                  mr_size_t val_buf_size,
                                  mr_bool_t *val_loaded) {
    mr_uint8_t raw[XSTORE_REC_HDR_RAW_SIZE + MR_CFG_XSTORE_KEY_MAX];
    mr_uint8_t trailer[XSTORE_TRAILER_RAW_SIZE];
    mr_uint8_t buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint32_t trailer_off, stored_crc, commit_magic;
    mr_uint32_t magic, total, remaining, head_len;
    mr_uint32_t crc, pos, chunk;
    mr_uint16_t r_klen, r_vlen;
    mr_uint64_t base, val_off;
    char *key_buf;
    mr_uint8_t flags;
    mr_err_t ret;

    /* Check record range */
    head_len = XSTORE_REC_HDR_RAW_SIZE + (mr_uint32_t)key_len;
    key_buf = (char *)&raw[XSTORE_REC_HDR_RAW_SIZE];
    if ((off >= store->config.sector_size)
        || ((store->config.sector_size - off) < head_len)) {
        return xstore_cache_check_mismatch(store, sec, off, key, key_len,
                                            verify_crc, key_buf);
    }
    remaining = store->config.sector_size - off;

    /* Read header and key together */
    base = xstore_sec_base(store, sec);
    ret = xstore_io_read(store, base + off, raw, head_len);
    if (ret != 0) {
        return ret;
    }

    /* Check record header */
    r_klen = xstore_get_le16(&raw[4]);
    r_vlen = xstore_get_le16(&raw[6]);
    magic = xstore_get_le32(&raw[0]);
    flags = raw[8];
    if ((magic != XSTORE_REC_MAGIC) || (r_klen != key_len) || (flags != 0U)
        || (raw[9] != 0U) || (raw[10] != 0U) || (raw[11] != 0U)) {
        return xstore_cache_check_mismatch(store, sec, off, key, key_len,
                                            verify_crc, key_buf);
    }

    /* Match record key */
    total = xstore_rec_calc_size(store, r_klen, r_vlen);
    if ((total > remaining) || (mr_memcmp(key_buf, key, key_len) != 0)) {
        return xstore_cache_check_mismatch(store, sec, off, key, key_len,
                                            verify_crc, key_buf);
    }

    /* Verify record CRC */
    if (verify_crc) {
        /* Read commit trailer */
        trailer_off = xstore_rec_trailer_off(store, total);
        ret = xstore_io_read(store, base + off + trailer_off, trailer,
                             sizeof(trailer));
        if (ret != 0) {
            return ret;
        }
        stored_crc = xstore_get_le32(&trailer[0]);
        commit_magic = xstore_get_le32(&trailer[4]);
        if (commit_magic != XSTORE_COMMIT_MAGIC) {
            return XSTORE_REC_PARSE_CORRUPT;
        }

        /* Check value against trailer CRC */
        crc = xstore_crc32_update(0xFFFFFFFFU, raw, head_len);
        val_off = base + off + head_len;
        if (val_buf && (val_buf_size >= (mr_size_t)r_vlen)) {
            /* Read into caller buffer */
            ret = xstore_io_read(store, val_off, val_buf, r_vlen);
            if (ret != 0) {
                return ret;
            }
            crc = xstore_crc32_update(crc, val_buf, r_vlen);
            if ((~crc) != stored_crc) {
                if (r_vlen > 0U) {
                    mr_memset(val_buf, 0, r_vlen);
                }
                return XSTORE_REC_PARSE_CORRUPT;
            }
            if (val_loaded) {
                *val_loaded = MR_TRUE;
            }
        } else {
            /* Verify value CRC in chunks */
            for (pos = 0U; pos < (mr_uint32_t)r_vlen; pos += chunk) {
                chunk = (mr_uint32_t)r_vlen - pos;
                if (chunk > (mr_uint32_t)sizeof(buf)) {
                    chunk = (mr_uint32_t)sizeof(buf);
                }
                ret = xstore_io_read(store, val_off + pos, buf, chunk);
                if (ret != 0) {
                    return ret;
                }
                crc = xstore_crc32_update(crc, buf, chunk);
            }
            if ((~crc) != stored_crc) {
                return XSTORE_REC_PARSE_CORRUPT;
            }
        }
    }

    /* Set record descriptor */
    if (rec) {
        rec->sec = sec;
        rec->off = off;
        rec->val_off = off + head_len;
        rec->total_size = total;
        rec->key_len = r_klen;
        rec->val_len = r_vlen;
        rec->flags = flags;
    }
    return 1;
}

static mr_err_t xstore_cache_delete(mr_xstore_t *store, const char *key,
                                    mr_uint16_t key_len) {
    mr_xstore_cache_entry_t *entry;
    mr_uint32_t index, start, h, i;
    int match;

    /* Find and delete entry */
    h = xstore_key_hash(key, key_len);
    start = h % MR_CFG_XSTORE_CACHE_SIZE;
    for (i = 0U; i < MR_CFG_XSTORE_CACHE_SIZE; i++) {
        /* Get cache entry */
        index = (start + i) % MR_CFG_XSTORE_CACHE_SIZE;
        entry = &store->cache[index];

        /* Stop at empty entry */
        if (entry->hash == XSTORE_CACHE_EMPTY) {
            return 0;
        }
        if (entry->hash == h) {
            /* Resolve hash collision */
            match = xstore_rec_read_cached(store, entry->sec, entry->off, key,
                                           key_len, MR_NULL, MR_FALSE, MR_NULL,
                                           0U, MR_NULL);
            if (match < 0) {
                return (mr_err_t)match;
            }
            if (match > 0) {
                /* Mark deleted slot */
                entry->hash = XSTORE_CACHE_TOMBSTONE;
                entry->sec = 0U;
                entry->off = 0U;
                return 0;
            }
        }
    }
    return 0;
}

static mr_err_t xstore_cache_upsert(mr_xstore_t *store, const char *key,
                                    mr_uint16_t key_len, mr_uint32_t sec,
                                    mr_uint32_t off) {
    mr_uint32_t free_idx, index, start, h, i;
    mr_xstore_cache_entry_t *entry;
    int match;

    /* Find cache entry */
    free_idx = MR_CFG_XSTORE_CACHE_SIZE;
    h = xstore_key_hash(key, key_len);
    start = h % MR_CFG_XSTORE_CACHE_SIZE;
    for (i = 0U; i < MR_CFG_XSTORE_CACHE_SIZE; i++) {
        /* Get cache entry */
        index = (start + i) % MR_CFG_XSTORE_CACHE_SIZE;
        entry = &store->cache[index];

        /* Find reusable slot */
        if (entry->hash == XSTORE_CACHE_EMPTY) {
            if (free_idx == MR_CFG_XSTORE_CACHE_SIZE) {
                free_idx = index;
            }
            break;
        }
        if (entry->hash == XSTORE_CACHE_TOMBSTONE) {
            if (free_idx == MR_CFG_XSTORE_CACHE_SIZE) {
                free_idx = index;
            }
            continue;
        }
        if (entry->hash == h) {
            /* Resolve hash collision */
            match = xstore_rec_read_cached(store, entry->sec, entry->off, key,
                                           key_len, MR_NULL, MR_FALSE, MR_NULL,
                                           0U, MR_NULL);
            if (match < 0) {
                return (mr_err_t)match;
            }
            if (match > 0) {
                /* Update record location */
                entry->sec = sec;
                entry->off = off;
                return 0;
            }
        }
    }

    /* Add cache entry */
    if (free_idx < MR_CFG_XSTORE_CACHE_SIZE) {
        store->cache[free_idx].hash = h;
        store->cache[free_idx].sec = sec;
        store->cache[free_idx].off = off;
    } else {
        /* Mark cache incomplete */
        store->cache_complete = MR_FALSE;
        store->cache[start].hash = h;
        store->cache[start].sec = sec;
        store->cache[start].off = off;
    }
    return 0;
}

static mr_err_t xstore_cache_replay_sec(mr_xstore_t *store, mr_uint32_t sec) {
    char key_buf[MR_CFG_XSTORE_KEY_MAX];
    xstore_rec_t rec;
    mr_uint32_t off;
    mr_err_t ret;
    int res;

    /* Replay sector records */
    off = store->sec_hdr_size;
    while (off < store->config.sector_size) {
        res = xstore_rec_parse(store, sec, off, &rec, MR_NULL, key_buf, MR_NULL,
                               0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            off += rec.total_size;
            continue;
        }

        /* Skip GC commit records */
        if ((rec.flags & XSTORE_REC_FLAG_GC_DONE) == 0U) {
            if ((rec.flags & XSTORE_REC_FLAG_DELETE) != 0U) {
                ret = xstore_cache_delete(store, key_buf, rec.key_len);
            } else {
                ret = xstore_cache_upsert(store, key_buf, rec.key_len, sec,
                                          rec.off);
            }
            if (ret != 0) {
                return ret;
            }
        }
        off += rec.total_size;
    }
    return 0;
}
#else
static mr_err_t xstore_cache_delete(mr_xstore_t *store, const char *key,
                                    mr_uint16_t key_len) {
    /* Ignore disabled cache */
    MR_IGNORE(store);
    MR_IGNORE(key);
    MR_IGNORE(key_len);
    return 0;
}

static mr_err_t xstore_cache_upsert(mr_xstore_t *store, const char *key,
                                    mr_uint16_t key_len, mr_uint32_t sec,
                                    mr_uint32_t off) {
    /* Ignore disabled cache */
    MR_IGNORE(store);
    MR_IGNORE(key);
    MR_IGNORE(key_len);
    MR_IGNORE(sec);
    MR_IGNORE(off);
    return 0;
}
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

static mr_err_t xstore_next_sector(const mr_xstore_t *store,
                                   mr_uint32_t bound_seq, mr_bool_t first_pass,
                                   mr_bool_t desc, mr_uint32_t *out_sec,
                                   mr_uint32_t *out_seq, mr_bool_t *found) {
    mr_uint32_t best_sec, best_seq, seq, s;
    mr_bool_t found_sec, valid;
    mr_err_t ret;

    /* Find next valid sector by sequence */
    found_sec = MR_FALSE;
    best_sec = 0U;
    best_seq = 0U;
    for (s = 0U; s < store->sector_count; s++) {
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }
        if (!valid) {
            continue;
        }
        if (!first_pass) {
            if (desc ? (seq >= bound_seq) : (seq <= bound_seq)) {
                continue;
            }
        }
        if ((!found_sec) || (desc ? (seq > best_seq) : (seq < best_seq))) {
            best_sec = s;
            best_seq = seq;
            found_sec = MR_TRUE;
        }
    }

    *out_sec = best_sec;
    *out_seq = best_seq;
    *found = found_sec;
    return 0;
}

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
static mr_err_t xstore_cache_rebuild(mr_xstore_t *store) {
    xstore_sec_entry_t order[XSTORE_SECTOR_ORDER_CACHE];
    mr_uint32_t best_sec, best_seq, lower_seq, count, i;
    mr_bool_t first_pass, found_sec;
    mr_err_t ret;

    /* Clear cache */
    xstore_cache_reset(store, MR_TRUE);

    /* Sort sectors on stack */
    if (store->sector_count <= XSTORE_SECTOR_ORDER_CACHE) {
        ret = xstore_sort_sectors(store, order, &count, MR_FALSE);
        if (ret != 0) {
            return ret;
        }
        for (i = 0U; i < count; i++) {
            ret = xstore_cache_replay_sec(store, order[i].sec);
            if (ret != 0) {
                return ret;
            }
        }
        return 0;
    }

    /* Replay sectors without extra RAM */
    lower_seq = 0U;
    while (1) {
        first_pass = (lower_seq == 0U) ? MR_TRUE : MR_FALSE;
        ret = xstore_next_sector(store, lower_seq, first_pass, MR_FALSE,
                                 &best_sec, &best_seq, &found_sec);
        if (ret != 0) {
            return ret;
        }
        if (!found_sec) {
            return 0;
        }

        /* Replay records from selected sector into cache */
        ret = xstore_cache_replay_sec(store, best_sec);
        if (ret != 0) {
            return ret;
        }
        lower_seq = best_seq;
    }
}
#else
static mr_err_t xstore_cache_rebuild(mr_xstore_t *store) {
    /* Ignore disabled cache */
    MR_IGNORE(store);
    return 0;
}
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

static mr_err_t xstore_mount(mr_xstore_t *store) {
    mr_bool_t valid, erased, has_done, torn, tail_erased;
    mr_uint32_t end_off, erase_sec, seq, s;
    xstore_sec_summary_t sum;
    mr_uint64_t tail_off;
    mr_err_t ret;

    /* Erase invalid sectors */
    for (s = 0U; s < store->sector_count; s++) {
        /* Read sector header */
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }

        /* Keep already erased sectors */
        if (!valid) {
            ret = xstore_range_is_erased(store, xstore_sec_base(store, s),
                                         store->config.sector_size, &erased);
            if (ret != 0) {
                return ret;
            }

            /* Erase dirty sector */
            if (!erased) {
                ret = xstore_io_erase_sec(store, s);
                if (ret != 0) {
                    return ret;
                }
            }
        }
    }

    /* Scan sectors */
    ret = xstore_scan_sectors(store, &sum);
    if (ret != 0) {
        return ret;
    }

    /* Recover interrupted GC */
    if (sum.valid_cnt == store->sector_count) {
        /* Check GC commit */
        ret = xstore_sec_has_gc_done(store, sum.newest_sec, &has_done);
        if (ret != 0) {
            return ret;
        }

        /* Drop the source only if the destination committed. */
        erase_sec = has_done ? sum.oldest_sec : sum.newest_sec;
        ret = xstore_io_erase_sec(store, erase_sec);
        if (ret != 0) {
            return ret;
        }

        /* Rescan recovered sectors */
        ret = xstore_scan_sectors(store, &sum);
        if (ret != 0) {
            return ret;
        }
    }

    /* Init empty store */
    if (sum.valid_cnt == 0U) {
        ret = xstore_sec_write_hdr(store, 0U, 1U);
        if (ret != 0) {
            return ret;
        }

        /* Set active sector */
        store->active_sector = 0U;
        store->active_seq = 1U;
        store->active_off = store->sec_hdr_size;
        store->active_sealed = MR_FALSE;

        /* Clear cache */
        xstore_cache_reset(store, MR_TRUE);
        return 0;
    }

    /* Find active tail */
    end_off = 0U;
    torn = MR_FALSE;
    ret = xstore_sec_scan_tail(store, sum.newest_sec, &end_off, &torn);
    if (ret != 0) {
        return ret;
    }

    /* Verify unwritten tail */
    if ((!torn) && (end_off < store->config.sector_size)) {
        tail_off = xstore_sec_base(store, sum.newest_sec) + end_off;
        tail_erased = MR_FALSE;
        ret = xstore_range_is_erased(store, tail_off,
                                     store->config.sector_size - end_off,
                                     &tail_erased);
        if (ret != 0) {
            return ret;
        }

        /* Mark active sector torn if tail is not erased */
        if (!tail_erased) {
            torn = MR_TRUE;
        }
    }

    /* Restore active sector */
    store->active_sector = sum.newest_sec;
    store->active_seq = sum.newest_seq;
    store->active_off = end_off;
    store->active_sealed = torn;

    /* Rebuild cache */
    return xstore_cache_rebuild(store);
}

static mr_err_t xstore_init(mr_xstore_t *store, const mr_clazz_t *clazz,
                            const mr_xstore_config_t *config,
                            const mr_xstore_ops_t *ops, void *priv) {
    mr_uint64_t sector_size;
    mr_uint32_t prog;
    mr_err_t ret;

    /* Check configuration */
    ret = xstore_validate_config(config);
    if (ret != 0) {
        return ret;
    }

    /* Init xstore */
    mr_memset(store, 0, sizeof(mr_xstore_t));
    store->config = *config;
    store->ops = ops;
    store->priv = priv;

    /* Set flash geometry */
    sector_size = config->sector_size;
    prog = config->program_size;
    store->sector_count = (mr_uint32_t)(config->size / sector_size);
    store->sec_hdr_size = xstore_align_up(XSTORE_SEC_HDR_RAW_SIZE, prog);
    store->trailer_size = xstore_align_up(XSTORE_TRAILER_RAW_SIZE, prog);
#if defined(MR_USE_MODULE_XSTORE_NAND)
    store->page_packed = (prog > XSTORE_NOR_PROG_SIZE_MAX) ? MR_TRUE : MR_FALSE;
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

    /* Size GC commit record */
    store->gc_done_size = xstore_rec_calc_size(store, 0U, 0U);

    /* Mount xstore */
    ret = xstore_mount(store);
    if (ret != 0) {
        return ret;
    }

    /* Init object */
    return mr_object_init((mr_object_t *)store, clazz);
}

mr_err_t mr_xstore_init(mr_xstore_t *store, const mr_xstore_config_t *config,
                        const mr_xstore_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xstore);

    /* Check parameter */
    MR_ASSERT(store != MR_NULL);
    MR_ASSERT(config != MR_NULL);
    MR_ASSERT(ops != MR_NULL);
    MR_ASSERT((ops->read != MR_NULL) && (ops->program != MR_NULL));
    MR_ASSERT(ops->erase != MR_NULL);

    /* Init xstore */
    return xstore_init(store, clazz, config, ops, priv);
}

mr_xstore_t *mr_xstore_create(const mr_xstore_config_t *config,
                              const mr_xstore_ops_t *ops, void *priv) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xstore);
    mr_xstore_t *store;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(config != MR_NULL);
    MR_ASSERT(ops != MR_NULL);
    MR_ASSERT((ops->read != MR_NULL) && (ops->program != MR_NULL));
    MR_ASSERT(ops->erase != MR_NULL);

    /* Allocate xstore */
    store = mr_malloc(sizeof(mr_xstore_t));
    if (!store) {
        return MR_NULL;
    }

    /* Init xstore */
    ret = xstore_init(store, clazz, config, ops, priv);
    if (ret != 0) {
        /* Free xstore */
        mr_free(store);
        return MR_NULL;
    }
    return store;
}

mr_err_t mr_xstore_del(mr_xstore_t *store) {
    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Delete object */
    mr_object_del((mr_object_t *)store);
    return 0;
}

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
static int xstore_cache_find(mr_xstore_t *store, const char *key,
                             mr_uint16_t key_len, xstore_rec_t *out,
                             void *val_buf, mr_size_t val_buf_size,
                             mr_bool_t *val_loaded) {
    mr_xstore_cache_entry_t *entry;
    mr_uint32_t index, start, h, i;
    int match;

    /* Find cache entry */
    h = xstore_key_hash(key, key_len);
    start = h % MR_CFG_XSTORE_CACHE_SIZE;
    for (i = 0U; i < MR_CFG_XSTORE_CACHE_SIZE; i++) {
        /* Get cache entry */
        index = (start + i) % MR_CFG_XSTORE_CACHE_SIZE;
        entry = &store->cache[index];

        /* Stop at empty entry */
        if (entry->hash == XSTORE_CACHE_EMPTY) {
            return 0;
        }
        if (entry->hash == h) {
            /* Verify cached record */
            match = xstore_rec_read_cached(store, entry->sec, entry->off, key,
                                           key_len, out, MR_TRUE, val_buf,
                                           val_buf_size, val_loaded);
            if (match == XSTORE_REC_PARSE_CORRUPT) {
                /* Drop bad slot without ending the probe chain. */
                entry->hash = XSTORE_CACHE_TOMBSTONE;
                entry->sec = 0U;
                entry->off = 0U;
                store->cache_complete = MR_FALSE;
                continue;
            }
            if (match != 0) {
                return match;
            }
        }
    }
    return 0;
}
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

static int xstore_find_latest_in_sec(const mr_xstore_t *store, mr_uint32_t sec,
                                     const char *key, mr_uint16_t key_len,
                                     xstore_rec_t *out) {
    mr_bool_t matched_in_sec, is_match;
    xstore_rec_t rec;
    mr_uint32_t off;
    int res;

    /* Scan sector records with key filter */
    off = store->sec_hdr_size;
    matched_in_sec = MR_FALSE;
    while (off < store->config.sector_size) {
        res = xstore_rec_parse(store, sec, off, &rec, MR_NULL, MR_NULL, key,
                               key_len, &is_match);
        if (res < 0) {
            return res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            off += rec.total_size;
            continue;
        }
        if (is_match) {
            *out = rec;
            matched_in_sec = MR_TRUE;
        }
        off += rec.total_size;
    }
    return matched_in_sec ? 1 : 0;
}

static int xstore_find_latest(const mr_xstore_t *store, const char *key,
                              mr_uint16_t key_len, xstore_rec_t *out) {
    xstore_sec_entry_t order[XSTORE_SECTOR_ORDER_CACHE];
    mr_uint32_t best_sec, best_seq, upper_seq, count, i;
    mr_bool_t first_pass, found_sec;
    mr_err_t ret;
    int res;

    /* Sort sectors on stack */
    if (store->sector_count <= XSTORE_SECTOR_ORDER_CACHE) {
        ret = xstore_sort_sectors(store, order, &count, MR_TRUE);
        if (ret != 0) {
            return ret;
        }
        for (i = 0U; i < count; i++) {
            res = xstore_find_latest_in_sec(store, order[i].sec, key, key_len,
                                            out);
            if (res != 0) {
                return res;
            }
        }
        return 0;
    }

    /* Scan sectors without extra RAM */
    upper_seq = MR_UINT32_MAX;
    first_pass = MR_TRUE;
    while (1) {
        ret = xstore_next_sector(store, upper_seq, first_pass, MR_TRUE,
                                 &best_sec, &best_seq, &found_sec);
        if (ret != 0) {
            return ret;
        }
        if (!found_sec) {
            return 0;
        }

        /* Search selected sector for latest matching record */
        res = xstore_find_latest_in_sec(store, best_sec, key, key_len, out);
        if (res != 0) {
            return res;
        }
        upper_seq = best_seq;
        first_pass = MR_FALSE;
    }
}

static int xstore_find_live_ex(mr_xstore_t *store, const char *key,
                               mr_uint16_t key_len, xstore_rec_t *out,
                               void *val_buf, mr_size_t val_buf_size,
                               mr_bool_t *val_loaded) {
    xstore_rec_t rec;
    int found;

    /* Init load result */
    if (val_loaded) {
        *val_loaded = MR_FALSE;
    }

#if (MR_CFG_XSTORE_CACHE_SIZE > 0U)
    /* Find cached record */
    found = xstore_cache_find(store, key, key_len, &rec, val_buf, val_buf_size,
                              val_loaded);
    if (found < 0) {
        return found;
    }
    if (found == 1) {
        if (out) {
            *out = rec;
        }
        return 1;
    }

    /* Check cache completeness */
    if (store->cache_complete == MR_TRUE) {
        return 0;
    }
#else
    MR_IGNORE(val_buf);
    MR_IGNORE(val_buf_size);
#endif /* (MR_CFG_XSTORE_CACHE_SIZE > 0U) */

    /* Find flash record */
    found = xstore_find_latest(store, key, key_len, &rec);
    if (found <= 0) {
        return found;
    }

    /* Check delete marker */
    if ((rec.flags & XSTORE_REC_FLAG_DELETE) != 0U) {
        return 0;
    }

    /* Update cache */
    if (xstore_cache_upsert(store, key, key_len, rec.sec, rec.off) != 0) {
        xstore_cache_reset(store, MR_FALSE);
    }

    /* Set record descriptor */
    if (out) {
        *out = rec;
    }
    return 1;
}

static int xstore_find_live(mr_xstore_t *store, const char *key,
                            mr_uint16_t key_len, xstore_rec_t *out) {
    return xstore_find_live_ex(store, key, key_len, out, MR_NULL, 0U, MR_NULL);
}

static int xstore_rec_is_live(mr_xstore_t *store, const xstore_rec_t *rec,
                              const char *key) {
    xstore_rec_t latest;
    int found;

    /* Check record flags */
    if ((rec->flags & (XSTORE_REC_FLAG_DELETE | XSTORE_REC_FLAG_GC_DONE))
        != 0U) {
        return 0;
    }

    /* Find live record */
    found = xstore_find_live(store, key, rec->key_len, &latest);
    if (found <= 0) {
        return found;
    }

    /* Check record location */
    if ((latest.sec == rec->sec) && (latest.off == rec->off)) {
        return 1;
    }
    return 0;
}

static mr_err_t xstore_sec_live_bytes(mr_xstore_t *store, mr_uint32_t sec,
                                      mr_uint32_t *live_bytes) {
    char key_buf[MR_CFG_XSTORE_KEY_MAX];
    mr_uint32_t total, off;
    xstore_rec_t rec;
    int live, res;

    /* Calculate live bytes */
    off = store->sec_hdr_size;
    total = 0U;
    for (; off < store->config.sector_size; off += rec.total_size) {
        /* Parse record */
        res = xstore_rec_parse(store, sec, off, &rec, MR_NULL, key_buf, MR_NULL,
                               0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            continue;
        }

        /* Check live record */
        /* Check if record is live and copy to active sector */
        live = xstore_rec_is_live(store, &rec, key_buf);
        if (live < 0) {
            return (mr_err_t)live;
        }
        if (live > 0) {
            total += rec.total_size;
        }
    }

    /* Set live bytes */
    *live_bytes = total;
    return 0;
}

static mr_err_t xstore_total_live_bytes(mr_xstore_t *store,
                                        mr_uint32_t *total_live) {
    mr_uint32_t seq, sec_live, s;
    mr_bool_t valid;
    mr_uint32_t sum;
    mr_err_t ret;

    /* Calculate live bytes */
    sum = 0U;
    for (s = 0U; s < store->sector_count; s++) {
        /* Read sector header */
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }
        if (!valid) {
            continue;
        }

        /* Count sector live bytes */
        ret = xstore_sec_live_bytes(store, s, &sec_live);
        if (ret != 0) {
            return ret;
        }
        sum += sec_live;
    }

    /* Set live bytes */
    *total_live = sum;
    return 0;
}

static mr_err_t xstore_rec_copy(mr_xstore_t *store, mr_uint32_t src_sec,
                                mr_uint32_t src_off, mr_uint32_t dst_sec,
                                mr_uint32_t dst_off, mr_uint32_t total_size) {
    mr_uint8_t buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint32_t body_size, chunk_cap, chunk;
    mr_uint64_t src_base, dst_base;
    mr_uint32_t pos, prog;
    mr_err_t ret;

    /* Prepare record copy */
    src_base = xstore_sec_base(store, src_sec) + src_off;
    dst_base = xstore_sec_base(store, dst_sec) + dst_off;
    prog = store->config.program_size;
    pos = 0U;

#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        /* Copy NAND pages */
        while (pos < total_size) {
            /* Read source page */
            ret = xstore_io_read(store, src_base + pos, store->page_buf, prog);
            if (ret != 0) {
                return ret;
            }

            /* Write destination page */
            ret = xstore_io_program(store, dst_base + pos, store->page_buf,
                                    prog);
            if (ret != 0) {
                return ret;
            }
            pos += prog;
        }
        return 0;
    }
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

    /* Prepare record body */
    chunk_cap = (mr_uint32_t)sizeof(buf) & ~(prog - 1U);
    body_size = total_size - store->trailer_size;

    /* Copy record body */
    while (pos < body_size) {
        /* Calculate chunk size */
        chunk = body_size - pos;
        if (chunk > chunk_cap) {
            chunk = chunk_cap;
        }

        /* Read source chunk */
        ret = xstore_io_read(store, src_base + pos, buf, chunk);
        if (ret != 0) {
            return ret;
        }

        /* Write destination chunk */
        ret = xstore_io_program(store, dst_base + pos, buf, chunk);
        if (ret != 0) {
            return ret;
        }
        pos += chunk;
    }

    /* Copy commit trailer last */
    ret = xstore_io_read(store, src_base + body_size, buf, store->trailer_size);
    if (ret != 0) {
        return ret;
    }
    return xstore_io_program(store, dst_base + body_size, buf,
                             store->trailer_size);
}

MR_INLINE mr_uint32_t xstore_active_space(const mr_xstore_t *store) {
    mr_uint32_t remaining;

    /* Check active tail */
    remaining = store->config.sector_size - store->active_off;
    if (store->active_sealed || (remaining < store->gc_done_size)) {
        return 0U;
    }
    return remaining - store->gc_done_size;
}

static void xstore_mark_recovery(mr_xstore_t *store) {
    /* Require remount before reuse */
    store->need_recovery = MR_TRUE;
    xstore_cache_reset(store, MR_FALSE);
}

static mr_err_t xstore_gc_pack_into_active(mr_xstore_t *store,
                                           mr_uint32_t src_sec,
                                           mr_bool_t *all_moved,
                                           mr_uint32_t *moved_bytes) {
    char key_buf[MR_CFG_XSTORE_KEY_MAX];
    mr_uint32_t copy_off, off;
    xstore_rec_t rec;
    int live, res;
    mr_err_t ret;

    /* Pack live records */
    off = store->sec_hdr_size;
    *all_moved = MR_TRUE;
    *moved_bytes = 0U;
    while (off < store->config.sector_size) {
        res = xstore_rec_parse(store, src_sec, off, &rec, MR_NULL, key_buf,
                               MR_NULL, 0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            off += rec.total_size;
            continue;
        }

        /* Check if record is live and copy to active sector */
        live = xstore_rec_is_live(store, &rec, key_buf);
        if (live < 0) {
            return (mr_err_t)live;
        }
        if (live > 0) {
            if (xstore_active_space(store) >= rec.total_size) {
                copy_off = store->active_off;
                ret = xstore_rec_copy(store, src_sec, rec.off,
                                      store->active_sector, copy_off,
                                      rec.total_size);
                if (ret != 0) {
                    store->active_sealed = MR_TRUE;
                    xstore_mark_recovery(store);
                    return ret;
                }
                store->active_off += rec.total_size;
                if (xstore_cache_upsert(store, key_buf, rec.key_len,
                                        store->active_sector, copy_off)
                    != 0) {
                    xstore_cache_reset(store, MR_FALSE);
                }
                *moved_bytes += rec.total_size;
            } else {
                *all_moved = MR_FALSE;
            }
        }
        off += rec.total_size;
    }
    return 0;
}

static mr_err_t xstore_gc_copy_live(mr_xstore_t *store, mr_uint32_t src_sec,
                                    mr_uint32_t dst_sec, mr_uint32_t *dst_off) {
    char key_buf[MR_CFG_XSTORE_KEY_MAX];
    mr_uint32_t copy_off, off;
    xstore_rec_t rec;
    int live, res;
    mr_err_t ret;

    /* Scan source sector */
    off = store->sec_hdr_size;
    while (off < store->config.sector_size) {
        /* Parse record */
        res = xstore_rec_parse(store, src_sec, off, &rec, MR_NULL, key_buf,
                               MR_NULL, 0U, MR_NULL);
        if (res < 0) {
            return (mr_err_t)res;
        }
        if (res == 0) {
            break;
        }
        if (res == XSTORE_REC_PARSE_CORRUPT) {
            off += rec.total_size;
            continue;
        }

        /* Check live record */
        /* Check if record is live and copy to active sector */
        live = xstore_rec_is_live(store, &rec, key_buf);
        if (live < 0) {
            return (mr_err_t)live;
        }
        if (live > 0) {
            /* Copy committed record */
            copy_off = *dst_off;
            ret = xstore_rec_copy(store, src_sec, rec.off, dst_sec, copy_off,
                                  rec.total_size);
            if (ret != 0) {
                return ret;
            }

            /* Update cache */
            ret = xstore_cache_upsert(store, key_buf, rec.key_len, dst_sec,
                                      copy_off);
            if (ret != 0) {
                return ret;
            }
            *dst_off += rec.total_size;
        }
        off += rec.total_size;
    }
    return 0;
}

MR_INLINE void xstore_put_le16(mr_uint8_t *buf, mr_uint16_t val) {
    /* Encode little-endian halfword */
    buf[0] = (mr_uint8_t)(val & 0xFFU);
    buf[1] = (mr_uint8_t)((val >> 8) & 0xFFU);
}

static mr_err_t xstore_writer_feed(xstore_writer_t *w, const void *data,
                                   mr_size_t len) {
    const mr_uint8_t *p;
    mr_size_t pos, take;
    mr_err_t ret;

    /* Update CRC */
    w->crc = xstore_crc32_update(w->crc, data, len);

    /* Fill program buffer */
    p = (const mr_uint8_t *)data;
    pos = 0U;
    while (pos < len) {
        take = (mr_size_t)(w->cap - w->used);
        if (take > (len - pos)) {
            take = len - pos;
        }
        mr_memcpy(&w->buf[w->used], p + pos, take);
        w->used += (mr_uint32_t)take;
        pos += take;

        /* Flush full buffer */
        if (w->used == w->cap) {
            ret = xstore_io_program(w->store, w->write_off, w->buf, w->cap);
            if (ret != 0) {
                return ret;
            }
            w->write_off += w->cap;
            w->used = 0U;
        }
    }
    return 0;
}

static mr_err_t xstore_rec_write(mr_xstore_t *store, mr_uint32_t sec,
                                 mr_uint32_t off, const char *key,
                                 mr_uint16_t key_len, const void *val,
                                 mr_uint16_t val_len, mr_uint8_t flags) {
    mr_uint8_t chunk_buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint8_t trailer[XSTORE_NOR_PROG_SIZE_MAX];
    mr_uint8_t hdr[XSTORE_REC_HDR_RAW_SIZE];
    mr_uint32_t aligned, prog;
    xstore_writer_t w;
    mr_err_t ret;

    /* Prepare record header */
    mr_memset(hdr, 0, sizeof(hdr));
    xstore_put_le32(&hdr[0], XSTORE_REC_MAGIC);
    xstore_put_le16(&hdr[4], key_len);
    xstore_put_le16(&hdr[6], val_len);
    hdr[8] = flags;

    /* Init writer */
    prog = store->config.program_size;
    w.store = store;
    w.write_off = xstore_sec_base(store, sec) + off;
    w.used = 0U;
    w.crc = 0xFFFFFFFFU;
#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        w.buf = store->page_buf;
        w.cap = prog;
    } else
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */
    {
        w.buf = chunk_buf;
        w.cap = (mr_uint32_t)sizeof(chunk_buf) & ~(prog - 1U);
    }

    /* Write record body */
    ret = xstore_writer_feed(&w, hdr, sizeof(hdr));
    if (ret != 0) {
        return ret;
    }
    if (key_len > 0U) {
        ret = xstore_writer_feed(&w, key, key_len);
        if (ret != 0) {
            return ret;
        }
    }
    if (val_len > 0U) {
        ret = xstore_writer_feed(&w, val, val_len);
        if (ret != 0) {
            return ret;
        }
    }

#if defined(MR_USE_MODULE_XSTORE_NAND)
    if (store->page_packed == MR_TRUE) {
        /* Each NAND page is programmed once, including the commit page. */
        if (w.used > (prog - XSTORE_TRAILER_RAW_SIZE)) {
            mr_memset(&w.buf[w.used], 0, prog - w.used);
            ret = xstore_io_program(store, w.write_off, w.buf, prog);
            if (ret != 0) {
                return ret;
            }
            w.write_off += prog;
            w.used = 0U;
        }

        /* Pad and commit final page */
        mr_memset(&w.buf[w.used], 0, (prog - XSTORE_TRAILER_RAW_SIZE) - w.used);
        xstore_put_le32(&w.buf[prog - XSTORE_TRAILER_RAW_SIZE], ~w.crc);
        xstore_put_le32(&w.buf[prog - 4U], XSTORE_COMMIT_MAGIC);
        return xstore_io_program(store, w.write_off, w.buf, prog);
    }
#endif /* defined(MR_USE_MODULE_XSTORE_NAND) */

    /* Flush pending record body */
    if (w.used > 0U) {
        aligned = xstore_align_up(w.used, prog);
        if (aligned > w.used) {
            mr_memset(&w.buf[w.used], 0, aligned - w.used);
        }
        ret = xstore_io_program(store, w.write_off, w.buf, aligned);
        if (ret != 0) {
            return ret;
        }
        w.write_off += aligned;
    }

    /* Write commit trailer */
    mr_memset(trailer, 0, store->trailer_size);
    xstore_put_le32(&trailer[0], ~w.crc);
    xstore_put_le32(&trailer[4], XSTORE_COMMIT_MAGIC);
    return xstore_io_program(store, w.write_off, trailer, store->trailer_size);
}

static mr_err_t xstore_gc_move(mr_xstore_t *store, mr_uint32_t src_sec,
                               mr_uint32_t dst_sec) {
    mr_uint32_t new_seq, dst_off;
    mr_err_t ret;

    /* Init GC destination */
    new_seq = store->active_seq + 1U;
    dst_off = store->sec_hdr_size;
    if (new_seq == 0U) {
        return -MR_ERANGE;
    }

    /* Write destination header */
    ret = xstore_sec_write_hdr(store, dst_sec, new_seq);
    if (ret != 0) {
        xstore_mark_recovery(store);
        return ret;
    }

    /* Copy live records */
    ret = xstore_gc_copy_live(store, src_sec, dst_sec, &dst_off);
    if (ret == 0) {
        /* Commit GC */
        ret = xstore_rec_write(store, dst_sec, dst_off, MR_NULL, 0U, MR_NULL,
                               0U, XSTORE_REC_FLAG_GC_DONE);
        if (ret == 0) {
            dst_off += store->gc_done_size;
        }
    }
    if (ret != 0) {
        /* Roll back GC */
        if (xstore_io_erase_sec(store, dst_sec) != 0) {
            xstore_mark_recovery(store);
        } else if (xstore_cache_rebuild(store) != 0) {
            xstore_mark_recovery(store);
        }
        return ret;
    }

    /* Erase source after commit */
    ret = xstore_io_erase_sec(store, src_sec);
    if (ret != 0) {
        xstore_mark_recovery(store);
        return ret;
    }

    /* Update active sector */
    store->active_sector = dst_sec;
    store->active_seq = new_seq;
    store->active_off = dst_off;
    store->active_sealed = MR_FALSE;
    return 0;
}

MR_INLINE mr_uint32_t xstore_max_record_space(const mr_xstore_t *store) {
    /* Reserve sector overhead */
    return store->config.sector_size - store->sec_hdr_size
         - store->gc_done_size;
}

static mr_err_t xstore_activate_sector(mr_xstore_t *store, mr_uint32_t sec) {
    mr_uint32_t new_seq;
    mr_err_t ret;

    /* Check sector sequence */
    new_seq = store->active_seq + 1U;
    if (new_seq == 0U) {
        return -MR_ERANGE;
    }

    /* Write sector header */
    ret = xstore_sec_write_hdr(store, sec, new_seq);
    if (ret != 0) {
        xstore_mark_recovery(store);
        return ret;
    }

    /* Update active sector */
    store->active_sector = sec;
    store->active_seq = new_seq;
    store->active_off = store->sec_hdr_size;
    store->active_sealed = MR_FALSE;
    return 0;
}

static mr_err_t xstore_ensure_space(mr_xstore_t *store, mr_uint32_t need) {
    mr_uint32_t total_live, total_usable, space_before;
    mr_uint32_t max_usable, attempts, stalled_moves;
    mr_uint32_t live_bytes, moved_bytes;
    mr_bool_t checked_capacity, all_moved;
    xstore_sec_summary_t sum;
    mr_err_t ret;

    /* Check record size */
    max_usable = xstore_max_record_space(store);
    if (need > max_usable) {
        return -MR_ERANGE;
    }

    /* Check append space */
    if (xstore_active_space(store) >= need) {
        return 0;
    }

    /* Reclaim space */
    checked_capacity = MR_FALSE;
    stalled_moves = 0U;
    for (attempts = 0U; attempts < (store->sector_count * 2U); attempts++) {
        /* Scan sectors */
        ret = xstore_scan_sectors(store, &sum);
        if (ret != 0) {
            return ret;
        }

        /* Activate free sector */
        if ((sum.valid_cnt < (store->sector_count - 1U)) && (sum.has_free)) {
            return xstore_activate_sector(store, sum.free_sec);
        }

        /* Check capacity */
        if (!checked_capacity) {
            total_usable = max_usable * (store->sector_count - 1U);
            ret = xstore_total_live_bytes(store, &total_live);
            if (ret != 0) {
                return ret;
            }

            /* Check usable capacity */
            if ((total_live > total_usable)
                || (need > (total_usable - total_live))) {
                return -MR_ENOMEM;
            }
            checked_capacity = MR_TRUE;
        }

        /* Count live bytes */
        ret = xstore_sec_live_bytes(store, sum.oldest_sec, &live_bytes);
        if (ret != 0) {
            return ret;
        }

        /* Erase empty sector */
        if (live_bytes == 0U) {
            ret = xstore_io_erase_sec(store, sum.oldest_sec);
            if (ret != 0) {
                xstore_mark_recovery(store);
                return ret;
            }

            /* Seal erased active sector */
            if (sum.oldest_sec == store->active_sector) {
                store->active_sealed = MR_TRUE;
            }
            stalled_moves = 0U;
            continue;
        }

        /* Pack live records */
        moved_bytes = 0U;
        if ((sum.oldest_sec != store->active_sector)
            && (xstore_active_space(store) > 0U)) {
            ret = xstore_gc_pack_into_active(store, sum.oldest_sec, &all_moved,
                                             &moved_bytes);
            if (ret != 0) {
                return ret;
            }
            if (all_moved) {
                /* Erase fully migrated source */
                ret = xstore_io_erase_sec(store, sum.oldest_sec);
                if (ret != 0) {
                    xstore_mark_recovery(store);
                    return ret;
                }
                if (xstore_active_space(store) >= need) {
                    return 0;
                }
                stalled_moves = 0U;
                continue;
            }
        }

        /* Check GC destination */
        if (!sum.has_free) {
            xstore_mark_recovery(store);
            return -MR_EIO;
        }

        /* Reclaim remaining records */
        space_before = xstore_active_space(store);
        ret = xstore_gc_move(store, sum.oldest_sec, sum.free_sec);
        if (ret != 0) {
            return ret;
        }

        /* Check remaining space */
        if (xstore_active_space(store) >= need) {
            return 0;
        }

        /* Check reclaim progress */
        if ((moved_bytes == 0U)
            && (xstore_active_space(store) <= space_before)) {
            stalled_moves++;
            if (stalled_moves >= sum.valid_cnt) {
                return -MR_ENOMEM;
            }
        } else {
            stalled_moves = 0U;
        }
    }
    return -MR_ENOMEM;
}

static mr_err_t xstore_check_key(const char *key, mr_uint16_t *key_len) {
    mr_size_t len;

    /* Check key */
    if (!key) {
        return -MR_EINVAL;
    }

    /* Check key length */
    len = mr_strlen(key);
    if (len == 0U) {
        return -MR_EINVAL;
    }
    if (len > MR_CFG_XSTORE_KEY_MAX) {
        return -MR_ENAMETOOLONG;
    }

    /* Set key length */
    *key_len = (mr_uint16_t)len;
    return 0;
}

MR_INLINE void xstore_lock(mr_xstore_t *store) {
    /* Call lock operation */
    if (store->ops->lock) {
        store->ops->lock(store->priv);
    }
}

static mr_err_t xstore_check_recovery(mr_xstore_t *store) {
    mr_err_t ret;

    /* Check recovery */
    if (!store->need_recovery) {
        return 0;
    }

    /* Mount xstore */
    ret = xstore_mount(store);
    if (ret == 0) {
        store->need_recovery = MR_FALSE;
    }
    return ret;
}

static mr_err_t xstore_rec_match_val(const mr_xstore_t *store,
                                     const xstore_rec_t *rec, const void *val,
                                     mr_uint16_t val_len, mr_bool_t *matched) {
    mr_uint8_t buf[MR_CFG_XSTORE_CHUNK_SIZE];
    mr_uint32_t pos, chunk;
    const mr_uint8_t *p;
    mr_uint64_t base;
    mr_err_t ret;

    /* Check value length */
    if (rec->val_len != val_len) {
        *matched = MR_FALSE;
        return 0;
    }

    /* Compare value chunks */
    base = xstore_sec_base(store, rec->sec) + rec->val_off;
    p = (const mr_uint8_t *)val;
    for (pos = 0U; pos < (mr_uint32_t)val_len; pos += chunk) {
        chunk = (mr_uint32_t)val_len - pos;
        if (chunk > (mr_uint32_t)sizeof(buf)) {
            chunk = (mr_uint32_t)sizeof(buf);
        }
        ret = xstore_io_read(store, base + pos, buf, chunk);
        if (ret != 0) {
            return ret;
        }
        if (mr_memcmp(buf, p + pos, chunk) != 0) {
            *matched = MR_FALSE;
            return 0;
        }
    }

    /* Set comparison result */
    *matched = MR_TRUE;
    return 0;
}

static const mr_xstore_default_t *xstore_find_default(const mr_xstore_t *store,
                                                      const char *key,
                                                      mr_uint16_t key_len) {
    const mr_xstore_default_t *def;
    mr_size_t i;

    /* Find default entry */
    for (i = 0U; i < store->config.default_count; i++) {
        def = &store->config.defaults[i];
        if ((mr_strlen(def->key) == (mr_size_t)key_len)
            && (mr_memcmp(def->key, key, key_len) == 0)) {
            return def;
        }
    }
    return MR_NULL;
}

MR_INLINE void xstore_unlock(mr_xstore_t *store) {
    /* Call unlock operation */
    if (store->ops->unlock) {
        store->ops->unlock(store->priv);
    }
}

static mr_err_t xstore_write(mr_xstore_t *store, const char *key,
                             const void *val, mr_size_t len,
                             mr_bool_t allow_gc) {
    const mr_xstore_default_t *def;
    mr_uint32_t write_off, need;
    xstore_rec_t existing;
    mr_uint16_t key_len;
    mr_bool_t same;
    mr_err_t ret;
    int found;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Check key */
    ret = xstore_check_key(key, &key_len);
    if (ret != 0) {
        return ret;
    }

    /* Check value */
    if ((len > 0U) && (!val)) {
        return -MR_EINVAL;
    }
    if (len > MR_UINT16_MAX) {
        return -MR_ERANGE;
    }

    /* Lock */
    xstore_lock(store);

    /* Check recovery */
    if ((!allow_gc) && (store->need_recovery)) {
        ret = -MR_EAGAIN;
        goto _exit;
    }
    ret = xstore_check_recovery(store);
    if (ret != 0) {
        goto _exit;
    }

    /* Find current value */
    found = xstore_find_live(store, key, key_len, &existing);
    if (found < 0) {
        ret = (mr_err_t)found;
        goto _exit;
    }
    if ((found > 0) && (existing.val_len == (mr_uint16_t)len)) {
        /* Compare existing value */
        same = MR_FALSE;
        ret = xstore_rec_match_val(store, &existing, val, (mr_uint16_t)len,
                                   &same);
        if (ret != 0) {
            goto _exit;
        }
        if (same) {
            ret = 0;
            goto _exit;
        }
    } else if (found == 0) {
        /* Compare default value */
        def = xstore_find_default(store, key, key_len);
        if (def && (def->len == len)
            && ((len == 0U) || (mr_memcmp(def->val, val, len) == 0))) {
            ret = 0;
            goto _exit;
        }
    }

    /* Allocate record space */
    need = xstore_rec_calc_size(store, key_len, (mr_uint16_t)len);
    if (allow_gc) {
        ret = xstore_ensure_space(store, need);
    } else if (need > xstore_max_record_space(store)) {
        ret = -MR_ERANGE;
    } else if (need > xstore_active_space(store)) {
        ret = -MR_EAGAIN;
    } else {
        ret = 0;
    }
    if (ret != 0) {
        goto _exit;
    }

    /* Write record */
    write_off = store->active_off;
    ret = xstore_rec_write(store, store->active_sector, write_off, key, key_len,
                           val, (mr_uint16_t)len, 0U);
    if (ret != 0) {
        /* Seal failed record tail */
        store->active_sealed = MR_TRUE;
        goto _exit;
    }

    /* Advance tail and update cache */
    store->active_off += need;
    if (xstore_cache_upsert(store, key, key_len, store->active_sector,
                            write_off)
        != 0) {
        /* Invalidate stale cache */
        xstore_cache_reset(store, MR_FALSE);
    }
_exit:
    /* Unlock */
    xstore_unlock(store);
    return ret;
}

mr_err_t mr_xstore_write(mr_xstore_t *store, const char *key, const void *val,
                         mr_size_t len) {
    /* Allow automatic GC */
    return xstore_write(store, key, val, len, MR_TRUE);
}

mr_err_t mr_xstore_try_write(mr_xstore_t *store, const char *key,
                             const void *val, mr_size_t len) {
    /* Skip automatic GC */
    return xstore_write(store, key, val, len, MR_FALSE);
}

mr_ssize_t mr_xstore_read(mr_xstore_t *store, const char *key, void *buf,
                          mr_size_t size) {
    const mr_xstore_default_t *def;
    mr_bool_t val_loaded;
    mr_uint64_t read_off;
    mr_uint16_t key_len;
    mr_ssize_t result;
    xstore_rec_t rec;
    mr_err_t ret;
    int found;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Check key */
    ret = xstore_check_key(key, &key_len);
    if (ret != 0) {
        return ret;
    }

    /* Lock */
    xstore_lock(store);

    /* Check recovery */
    ret = xstore_check_recovery(store);
    if (ret != 0) {
        result = ret;
        goto _exit;
    }

    /* Find value */
    found = xstore_find_live_ex(store, key, key_len, &rec, buf, size,
                                &val_loaded);
    if (found < 0) {
        result = found;
        goto _exit;
    }
    if (found == 0) {
        /* Find default value */
        def = xstore_find_default(store, key, key_len);
        if (!def) {
            result = -MR_ENOENT;
            goto _exit;
        }

        /* Check output buffer */
        if (!buf) {
            result = (mr_ssize_t)def->len;
            goto _exit;
        }
        if (size < def->len) {
            result = -MR_ERANGE;
            goto _exit;
        }

        /* Read default value */
        if (def->len > 0U) {
            mr_memcpy(buf, def->val, def->len);
        }
        result = (mr_ssize_t)def->len;
        goto _exit;
    }

    /* Check output buffer */
    if (!buf) {
        result = (mr_ssize_t)rec.val_len;
        goto _exit;
    }
    if (size < (mr_size_t)rec.val_len) {
        result = -MR_ERANGE;
        goto _exit;
    }

    /* Reuse verified value */
    if (val_loaded) {
        result = (mr_ssize_t)rec.val_len;
    } else {
        read_off = xstore_sec_base(store, rec.sec) + rec.val_off;
        ret = xstore_io_read(store, read_off, buf, rec.val_len);
        result = (ret != 0) ? (mr_ssize_t)ret : (mr_ssize_t)rec.val_len;
    }
_exit:
    /* Unlock */
    xstore_unlock(store);
    return result;
}

mr_err_t mr_xstore_remove(mr_xstore_t *store, const char *key) {
    mr_uint16_t key_len;
    mr_uint32_t need;
    mr_err_t ret;
    int found;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Check key */
    ret = xstore_check_key(key, &key_len);
    if (ret != 0) {
        return ret;
    }

    /* Lock */
    xstore_lock(store);

    /* Check recovery */
    ret = xstore_check_recovery(store);
    if (ret != 0) {
        goto _exit;
    }

    /* Find value */
    found = xstore_find_live(store, key, key_len, MR_NULL);
    if (found < 0) {
        ret = (mr_err_t)found;
        goto _exit;
    }

    /* Check record existence */
    if (found == 0) {
        ret = -MR_ENOENT;
        goto _exit;
    }

    /* Allocate record space */
    need = xstore_rec_calc_size(store, key_len, 0U);
    ret = xstore_ensure_space(store, need);
    if (ret != 0) {
        goto _exit;
    }

    /* Write delete record */
    ret = xstore_rec_write(store, store->active_sector, store->active_off, key,
                           key_len, MR_NULL, 0U, XSTORE_REC_FLAG_DELETE);
    if (ret != 0) {
        /* Seal failed record tail */
        store->active_sealed = MR_TRUE;
        goto _exit;
    }

    /* Advance tail and update cache */
    store->active_off += need;
    if (xstore_cache_delete(store, key, key_len) != 0) {
        xstore_cache_reset(store, MR_FALSE);
    }
_exit:
    /* Unlock */
    xstore_unlock(store);
    return ret;
}

mr_bool_t mr_xstore_exists(mr_xstore_t *store, const char *key) {
    /* Check value existence */
    return (mr_xstore_read(store, key, MR_NULL, 0U) >= 0) ? MR_TRUE : MR_FALSE;
}

static mr_err_t xstore_walk_live(mr_xstore_t *store, xstore_live_cb_t *cb,
                                 void *param) {
    char key_buf[MR_CFG_XSTORE_KEY_MAX + 1U];
    const mr_xstore_default_t *def;
    int found, live, res, cb_ret;
    mr_uint32_t seq, off, s;
    mr_uint16_t key_len;
    xstore_rec_t rec;
    mr_bool_t valid;
    mr_err_t ret;
    mr_size_t i;

    /* Walk flash records */
    for (s = 0U; s < store->sector_count; s++) {
        ret = xstore_sec_read_hdr(store, s, &seq, &valid);
        if (ret != 0) {
            return ret;
        }
        if (!valid) {
            continue;
        }

        /* Walk all records in sector */
        off = store->sec_hdr_size;
        while (off < store->config.sector_size) {
            res = xstore_rec_parse(store, s, off, &rec, MR_NULL, key_buf,
                                   MR_NULL, 0U, MR_NULL);
            if (res < 0) {
                return (mr_err_t)res;
            }
            if (res == 0) {
                break;
            }
            if (res == XSTORE_REC_PARSE_CORRUPT) {
                off += rec.total_size;
                continue;
            }

            /* Check if record is live and copy to active sector */
        live = xstore_rec_is_live(store, &rec, key_buf);
            if (live < 0) {
                return (mr_err_t)live;
            }
            if (live > 0) {
                key_buf[rec.key_len] = '\0';
                cb_ret = cb(key_buf, rec.val_len, rec.total_size, MR_FALSE,
                            param);
                if (cb_ret != 0) {
                    return cb_ret;
                }
            }
            off += rec.total_size;
        }
    }

    /* Walk unshadowed defaults */
    for (i = 0U; i < store->config.default_count; i++) {
        def = &store->config.defaults[i];
        key_len = (mr_uint16_t)mr_strlen(def->key);

        /* Emit default entry if not overridden on flash */
        found = xstore_find_live(store, def->key, key_len, MR_NULL);
        if (found < 0) {
            return (mr_err_t)found;
        }
        if (found == 0) {
            cb_ret = cb(def->key, def->len, 0U, MR_TRUE, param);
            if (cb_ret != 0) {
                return cb_ret;
            }
        }
    }
    return 0;
}

typedef struct xstore_foreach_ctx {
    mr_xstore_iter_t *iter;
    void *param;
} xstore_foreach_ctx_t;

static int xstore_foreach_cb(const char *key, mr_size_t val_len,
                             mr_uint32_t rec_size, mr_bool_t is_default,
                             void *param) {
    xstore_foreach_ctx_t *ctx;

    MR_IGNORE(rec_size);
    MR_IGNORE(is_default);

    /* Call iterator under store lock */
    ctx = (xstore_foreach_ctx_t *)param;
    return ctx->iter(key, val_len, ctx->param);
}

mr_err_t mr_xstore_foreach(mr_xstore_t *store, mr_xstore_iter_t *iter,
                           void *param) {
    xstore_foreach_ctx_t ctx;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));
    MR_ASSERT(iter != MR_NULL);

    /* Lock */
    xstore_lock(store);

    /* Check recovery */
    ret = xstore_check_recovery(store);
    if (ret == 0) {
        /* Walk live entries */
        ctx.iter = iter;
        ctx.param = param;
        ret = xstore_walk_live(store, xstore_foreach_cb, &ctx);
    }

    /* Unlock */
    xstore_unlock(store);
    return ret;
}

mr_err_t mr_xstore_defaults(mr_xstore_t *store,
                            const mr_xstore_default_t *defaults,
                            mr_size_t count) {
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Check defaults */
    ret = xstore_validate_defaults(defaults, count);
    if (ret != 0) {
        return ret;
    }

    /* Lock */
    xstore_lock(store);

    /* Update defaults */
    store->config.defaults = defaults;
    store->config.default_count = count;

    /* Unlock */
    xstore_unlock(store);
    return 0;
}

static mr_err_t xstore_gc_step(mr_xstore_t *store) {
    mr_uint32_t active_space, dst_space, min_record, live_bytes;
    xstore_sec_summary_t sum;
    mr_err_t ret;

    /* Skip an empty active sector */
    dst_space = xstore_max_record_space(store);
    active_space = xstore_active_space(store);
    if (active_space >= dst_space) {
        return 0;
    }

    /* Find a free sector */
    ret = xstore_scan_sectors(store, &sum);
    if (ret != 0) {
        return ret;
    }
    if ((!sum.has_free) || (sum.valid_cnt == 0U)) {
        xstore_mark_recovery(store);
        return -MR_EIO;
    }
    if (sum.valid_cnt < (store->sector_count - 1U)) {
        /* Keep one free sector for GC */
        return xstore_activate_sector(store, sum.free_sec);
    }

    /* Count live bytes */
    ret = xstore_sec_live_bytes(store, sum.oldest_sec, &live_bytes);
    if (ret != 0) {
        return ret;
    }
    if (live_bytes == 0U) {
        /* Reclaim without moving records */
        if (store->active_seq == MR_UINT32_MAX) {
            return -MR_ERANGE;
        }
        ret = xstore_io_erase_sec(store, sum.oldest_sec);
        if (ret != 0) {
            xstore_mark_recovery(store);
            return ret;
        }
        return xstore_activate_sector(store, sum.free_sec);
    }

    /* Reserve GC commit space */
    if ((live_bytes > dst_space)
        || ((dst_space - live_bytes) < store->gc_done_size)) {
        return 0;
    }
    dst_space -= live_bytes + store->gc_done_size;

    /* Skip unprofitable move */
    min_record = xstore_rec_calc_size(store, 1U, 0U);
    if ((dst_space <= active_space) || (dst_space < min_record)) {
        return 0;
    }
    return xstore_gc_move(store, sum.oldest_sec, sum.free_sec);
}

mr_err_t mr_xstore_gc_step(mr_xstore_t *store) {
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Lock */
    xstore_lock(store);

    /* Recover or reclaim */
    if (store->need_recovery) {
        ret = xstore_check_recovery(store);
    } else {
        ret = xstore_gc_step(store);
    }

    /* Unlock */
    xstore_unlock(store);
    return ret;
}

mr_err_t mr_xstore_clear(mr_xstore_t *store) {
    mr_uint32_t s;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));

    /* Lock */
    xstore_lock(store);

    /* Erase sectors */
    for (s = 0U; s < store->sector_count; s++) {
        ret = xstore_io_erase_sec(store, s);
        if (ret != 0) {
            xstore_mark_recovery(store);
            goto _exit;
        }
    }

    /* Init first sector */
    ret = xstore_sec_write_hdr(store, 0U, 1U);
    if (ret != 0) {
        xstore_mark_recovery(store);
        goto _exit;
    }

    /* Reset xstore */
    store->active_sector = 0U;
    store->active_seq = 1U;
    store->active_off = store->sec_hdr_size;
    store->active_sealed = MR_FALSE;
    store->need_recovery = MR_FALSE;

    /* Clear cache */
    xstore_cache_reset(store, MR_TRUE);
_exit:
    /* Unlock */
    xstore_unlock(store);
    return ret;
}

typedef struct xstore_stat_ctx {
    mr_uint32_t used;
    mr_uint32_t keys;
} xstore_stat_ctx_t;

static int xstore_stat_cb(const char *key, mr_size_t val_len,
                          mr_uint32_t rec_size, mr_bool_t is_default,
                          void *param) {
    xstore_stat_ctx_t *ctx;

    MR_IGNORE(key);
    MR_IGNORE(val_len);

    /* Count live entry */
    ctx = (xstore_stat_ctx_t *)param;
    if (!is_default) {
        ctx->used += rec_size;
    }
    ctx->keys++;
    return 0;
}

mr_err_t mr_xstore_stat(mr_xstore_t *store, mr_xstore_stat_t *stat) {
    mr_uint32_t total_usable;
    xstore_stat_ctx_t ctx;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((store != MR_NULL) && MR_OBJECT_IS_INITED(store));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(store, xstore));
    MR_ASSERT(stat != MR_NULL);

    /* Calculate capacity */
    total_usable = xstore_max_record_space(store) * (store->sector_count - 1U);

    /* Lock */
    xstore_lock(store);

    /* Check recovery */
    ret = xstore_check_recovery(store);
    if (ret != 0) {
        goto _exit;
    }

    /* Count live records */
    ctx.used = 0U;
    ctx.keys = 0U;
    ret = xstore_walk_live(store, xstore_stat_cb, &ctx);
    if (ret != 0) {
        goto _exit;
    }

    /* Update statistics */
    stat->free_bytes = (total_usable > ctx.used) ? (total_usable - ctx.used)
                                                 : 0U;
    stat->sector_size = store->config.sector_size;
    stat->active_sector = store->active_sector;
    stat->sector_count = store->sector_count;
    stat->active_seq = store->active_seq;
    stat->used_bytes = ctx.used;
    stat->key_count = ctx.keys;
_exit:
    /* Unlock */
    xstore_unlock(store);
    return ret;
}

static void xstore_statik_release(mr_object_t *obj) {
    /* No static resources to free */
    MR_IGNORE(obj);
}

static void xstore_dynamic_release(mr_object_t *obj) {
    mr_xstore_t *store;

    /* Get xstore */
    store = MR_CONTAINER_OF(obj, mr_xstore_t, parent);

    /* Free xstore */
    mr_free(store);
}
#endif /* defined(MR_USE_MODULE_XSTORE) */
