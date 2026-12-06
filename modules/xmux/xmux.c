/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xmux/mr_xmux.h>
#if defined(MR_USE_MODULE_XMUX)
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_string.h>

/* XMux clazzes(static) */
static void xmux_statik_release(mr_object_t *obj);
static void xmux_ch_statik_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xmux, xmux_statik_release, MR_NULL, MR_NULL);
MR_CLAZZES_DEFINE(xmux_ch, xmux_ch_statik_release, MR_NULL, MR_NULL);

/* XMux wire header flag definitions */
#define XMUX_FLAG_CRC_MASK              (0x03U)

/* XMux RX decoder state definitions */
#define XMUX_RX_IDLE                    (0U)
#define XMUX_RX_IN_FRAME                (1U)
#define XMUX_RX_ERROR                   (2U)

/* XMux lock */
static mr_spinlock_t __xmux_lock = MR_SPINLOCK_INIT();

/* Streaming COBS encoder type */
typedef struct xmux_cobs_enc {
    mr_uint8_t *dst;
    mr_size_t cap;
    mr_size_t code_idx;
    mr_size_t out_idx;
    mr_uint8_t code;
    mr_bool_t overflow;
} xmux_cobs_enc_t;

static mr_err_t xmux_crc_validate_mode(mr_xmux_crc_t crc) {
    /* Check CRC support */
    switch (crc) {
        case MR_XMUX_CRC_NONE:
            return 0;
        case MR_XMUX_CRC_16:
#if defined(MR_USE_MODULE_XMUX_CRC16)
            return 0;
#else
            return -MR_ENOSYS;
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
        case MR_XMUX_CRC_32:
#if defined(MR_USE_MODULE_XMUX_CRC32)
            return 0;
#else
            return -MR_ENOSYS;
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */
        default:
            return -MR_EINVAL;
    }
}

static mr_size_t xmux_crc_size(mr_uint8_t crc_mode) {
    switch (crc_mode) {
        case (mr_uint8_t)MR_XMUX_CRC_NONE:
            return 0U;
        case (mr_uint8_t)MR_XMUX_CRC_16:
            return 2U;
        case (mr_uint8_t)MR_XMUX_CRC_32:
            return 4U;
        default:
            return 0U;
    }
}

static mr_size_t xmux_derive_mtu(mr_size_t tx_buf_size, mr_size_t crc_len) {
    mr_size_t overhead, raw_max;

    /* Calculate frame overhead */
    overhead = MR_XMUX_HEADER_SIZE + crc_len;
    if (tx_buf_size <= (overhead + 2U)) {
        return 0U;
    }

    /* Fit worst-case COBS frame */
    raw_max = tx_buf_size - 2U;
    while ((raw_max > overhead)
           && ((MR_XMUX_COBS_MAX_SIZE(raw_max) + 1U) > tx_buf_size)) {
        raw_max--;
    }
    return (raw_max > overhead) ? (raw_max - overhead) : 0U;
}

mr_err_t mr_xmux_init(mr_xmux_t *mux, const mr_xmux_config_t *config) {
    mr_size_t max_mtu, crc_len, mtu;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && (config != MR_NULL));

    /* Check CRC mode */
    ret = xmux_crc_validate_mode(config->crc);
    if (ret != 0) {
        return ret;
    }
    crc_len = xmux_crc_size((mr_uint8_t)config->crc);

    /* Check static buffers */
    if (((config->tx_buf == MR_NULL) && (config->tx_buf_size > 0U))
        || ((config->tx_buf != MR_NULL) && (config->tx_buf_size == 0U))
        || ((config->rx_buf == MR_NULL) && (config->rx_buf_size > 0U))
        || ((config->rx_buf != MR_NULL) && (config->rx_buf_size == 0U))) {
        return -MR_EINVAL;
    }

    /* Check MTU */
    mtu = 0U;
    if (config->tx_buf_size > 0U) {
        max_mtu = xmux_derive_mtu(config->tx_buf_size, crc_len);
        if (max_mtu == 0U) {
            return -MR_EINVAL;
        }
        mtu = (config->mtu == 0U) ? max_mtu : config->mtu;
        if (mtu > max_mtu) {
            return -MR_EINVAL;
        }
    }
    if ((config->rx_buf_size > 0U)
        && (config->rx_buf_size < (MR_XMUX_HEADER_SIZE + crc_len))) {
        return -MR_EINVAL;
    }

    /* Init xmux */
    mr_memset(mux, 0, sizeof(*mux));
    mr_list_init(&mux->channels);
    mux->rx_default = config->rx_default;
    mux->tx_buf = config->tx_buf;
    mux->tx_cap = config->tx_buf_size;
    mux->rx_buf = config->rx_buf;
    mux->rx_cap = config->rx_buf_size;
    mux->crc_mode = (mr_uint8_t)config->crc;
    mux->rx_state = XMUX_RX_IDLE;
    mux->ops = config->ops;
    mux->priv = config->priv;
    mux->mtu = mtu;

    /* Init object */
    return mr_object_init((mr_object_t *)mux, MR_CLAZZES_STATIK(xmux));
}

static void xmux_ch_detach(mr_xmux_ch_t *ch) {
    if (!ch->owner) {
        return;
    }

    /* Unlink channel from mux */
    mr_list_del(&ch->list);
    ch->owner = MR_NULL;
}

static void xmux_detach_all(mr_xmux_t *mux) {
    mr_xmux_ch_t *ch;
    mr_list_t *pos, *next;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Mark closing and detach all channels */
    mux->closing = MR_TRUE;
    MR_LIST_FOR_EACH_SAFE(pos, next, &mux->channels) {
        ch = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
        xmux_ch_detach(ch);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
}

mr_err_t mr_xmux_del(mr_xmux_t *mux) {
    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Detach channels */
    xmux_detach_all(mux);

    /* Delete object */
    mr_object_del((mr_object_t *)mux);
    return 0;
}

mr_err_t mr_xmux_ch_init(mr_xmux_ch_t *ch, const mr_xmux_ch_config_t *config) {
    /* Check parameter */
    MR_ASSERT((ch != MR_NULL) && (config != MR_NULL));

    /* Check channel TX buffer */
    if (((config->tx_buf == MR_NULL) && (config->tx_buf_size > 0U))
        || ((config->tx_buf != MR_NULL) && (config->tx_buf_size == 0U))) {
        return -MR_EINVAL;
    }

    /* Init channel */
    mr_memset(ch, 0, sizeof(*ch));
    mr_list_init(&ch->list);
    ch->owner = MR_NULL;
    ch->rx_entry = config->rx_entry;
    ch->priv = config->priv;
    ch->id = config->id;
    ch->prio = config->prio;

    /* Init channel TX FIFO */
    if (config->tx_buf_size > 0U) {
        if (mr_fifo_init(&ch->tx_fifo, config->tx_buf,
                         (mr_uint32_t)config->tx_buf_size, 1U)
            == 0U) {
            return -MR_EINVAL;
        }
    }

    /* Init object */
    return mr_object_init((mr_object_t *)ch, MR_CLAZZES_STATIK(xmux_ch));
}

mr_err_t mr_xmux_ch_del(mr_xmux_ch_t *ch) {
    int mask;

    /* Check parameter */
    MR_ASSERT((ch != MR_NULL) && MR_OBJECT_IS_INITED(ch));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(ch, xmux_ch));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Detach channel from mux */
    xmux_ch_detach(ch);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Delete object */
    mr_object_del((mr_object_t *)ch);
    return 0;
}

static mr_xmux_ch_t *xmux_find_locked(mr_xmux_t *mux, mr_uint8_t id) {
    mr_xmux_ch_t *ch;
    mr_list_t *pos;

    /* Find channel */
    MR_LIST_FOR_EACH(pos, &mux->channels) {
        ch = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
        if (ch->id == id) {
            return ch;
        }
    }
    return MR_NULL;
}

mr_err_t mr_xmux_register(mr_xmux_t *mux, mr_xmux_ch_t *ch) {
    mr_xmux_ch_t *current;
    mr_list_t *insert, *pos;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));
    MR_ASSERT((ch != MR_NULL) && MR_OBJECT_IS_INITED(ch));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(ch, xmux_ch));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check registration */
    if (mux->closing) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    if ((ch->owner != MR_NULL) || (xmux_find_locked(mux, ch->id) != MR_NULL)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_EEXIST;
    }

    /* Find priority position */
    /* Lower numeric priority is scheduled first; equal priorities stay FIFO. */
    insert = &mux->channels;
    MR_LIST_FOR_EACH(pos, &mux->channels) {
        current = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
        if (ch->prio < current->prio) {
            insert = pos;
            break;
        }
    }

    /* Register channel */
    ch->owner = mux;
    mr_list_add(insert, &ch->list);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

mr_err_t mr_xmux_unregister(mr_xmux_ch_t *ch) {
    int mask;

    /* Check parameter */
    MR_ASSERT((ch != MR_NULL) && MR_OBJECT_IS_INITED(ch));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(ch, xmux_ch));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check channel owner */
    if (!ch->owner) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENOENT;
    }
    xmux_ch_detach(ch);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

mr_xmux_ch_t *mr_xmux_find(mr_xmux_t *mux, mr_uint8_t id) {
    mr_xmux_ch_t *ch;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Find channel by ID */
    ch = xmux_find_locked(mux, id);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return ch;
}

mr_ssize_t mr_xmux_ch_write(mr_xmux_ch_t *ch, const void *data, mr_size_t len) {
    void (*kick)(void *);
    mr_xmux_t *owner;
    mr_uint32_t written, dropped;
    void *kick_priv;
    int mask;

    /* Check parameter */
    MR_ASSERT((ch != MR_NULL) && MR_OBJECT_IS_INITED(ch));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(ch, xmux_ch));
    if (len == 0U) {
        return 0;
    }
    if (data == MR_NULL) {
        return -MR_EINVAL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check channel state */
    owner = ch->owner;
    if ((owner == MR_NULL) || owner->closing) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    if (ch->tx_fifo.capacity == 0U) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENOSYS;
    }

    /* Write TX FIFO */
    written = mr_fifo_write(&ch->tx_fifo, data, (mr_uint32_t)len);
    dropped = (mr_uint32_t)len - written;
    if (dropped > 0U) {
        owner->stats.tx_drop += dropped;
        ch->tx_drop += dropped;
    }

    /* Capture idle kick */
    /* Hold the mux reference while tx_kick runs outside the global lock. */
    kick = MR_NULL;
    kick_priv = MR_NULL;
    if ((written > 0U) && (!owner->tx_active) && (owner->tx_len == 0U)
        && (owner->ops != MR_NULL) && (owner->ops->tx_kick != MR_NULL)
        && mr_xmux_get(owner)) {
        kick = owner->ops->tx_kick;
        kick_priv = owner->priv;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Call TX kick */
    if (kick != MR_NULL) {
        kick(kick_priv);
        mr_xmux_put(owner);
    }
    return (mr_ssize_t)written;
}

mr_size_t mr_xmux_ch_tx_pending(mr_xmux_ch_t *ch) {
    /* Check parameter */
    MR_ASSERT((ch != MR_NULL) && MR_OBJECT_IS_INITED(ch));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(ch, xmux_ch));

    /* Check channel TX FIFO */
    if (ch->tx_fifo.capacity == 0U) {
        return 0U;
    }
    return (mr_size_t)mr_fifo_len(&ch->tx_fifo);
}

static mr_err_t xmux_tx_drive(mr_xmux_t *mux) {
    const mr_xmux_ops_t *ops;
    mr_size_t remain;
    mr_ssize_t sent;
    mr_err_t ret;
    void *priv;

    /* Get transport */
    ops = mux->ops;
    priv = mux->priv;
    if ((ops == MR_NULL) || (ops->send == MR_NULL)) {
        return -MR_ENOSYS;
    }

    /* Send staged frame */
    while (mux->tx_pos < mux->tx_len) {
        remain = mux->tx_len - mux->tx_pos;
        sent = ops->send(priv, &mux->tx_buf[mux->tx_pos], remain);
        if (sent > 0) {
            if ((mr_size_t)sent > remain) {
                sent = (mr_ssize_t)remain;
            }
            mux->tx_pos += (mr_size_t)sent;
        } else if ((sent == 0) || (sent == -MR_EAGAIN)) {
            return -MR_EAGAIN;
        } else {
            return (mr_err_t)sent;
        }
    }

    /* Flush transport */
    if (ops->flush != MR_NULL) {
        ret = ops->flush(priv);
        if (ret != 0) {
            return ret;
        }
    }
    return 0;
}

static void xmux_stat_inc(mr_uint32_t *counter) {
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Update statistic */
    (*counter)++;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
}

static void xmux_tx_discard(mr_xmux_t *mux) {
    /* A partial COBS frame needs a delimiter before the next frame. */
    if ((mux->tx_pos > 0U) && (mux->tx_pos < mux->tx_len)) {
        mux->tx_resync = MR_TRUE;
    }

    /* Clear staged frame */
    mux->tx_payload_len = 0U;
    mux->tx_len = 0U;
    mux->tx_pos = 0U;
}

static mr_xmux_ch_t *xmux_pick_next_ch_or_idle(mr_xmux_t *mux) {
    mr_xmux_ch_t *picked, *ch;
    mr_list_t *pos;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Pick highest priority channel */
    picked = MR_NULL;
    if (!mux->closing) {
        MR_LIST_FOR_EACH(pos, &mux->channels) {
            ch = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
            if ((ch->tx_fifo.capacity > 0U)
                && (!mr_fifo_is_empty(&ch->tx_fifo))
                && mr_xmux_ch_get(ch)) {
                picked = ch;
                break;
            }
        }
    }

    /* Release idle ownership */
    /* Keep queue scan and tx_active clear atomic so writers cannot miss
     * tx_kick. */
    if (picked == MR_NULL) {
        mux->tx_active = MR_FALSE;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return picked;
}

#if defined(MR_USE_MODULE_XMUX_CRC16)
static mr_uint16_t xmux_crc16_update(mr_uint16_t crc, const mr_uint8_t *data,
                                     mr_size_t len) {
    mr_size_t i;
    mr_uint8_t bit;

    /* CRC-16/CCITT-FALSE(poly 0x1021, init 0xFFFF) */
    for (i = 0U; i < len; i++) {
        crc ^= (mr_uint16_t)((mr_uint16_t)data[i] << 8U);
        for (bit = 0U; bit < 8U; bit++) {
            if ((crc & 0x8000U) != 0U) {
                crc = (mr_uint16_t)((crc << 1U) ^ 0x1021U);
            } else {
                crc = (mr_uint16_t)(crc << 1U);
            }
        }
    }
    return crc;
}
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */

#if defined(MR_USE_MODULE_XMUX_CRC32)
static mr_uint32_t xmux_crc32_update(mr_uint32_t crc, const mr_uint8_t *data,
                                     mr_size_t len) {
    mr_size_t i;
    mr_uint8_t bit;

    /* CRC-32 IEEE 802.3(reflected poly 0xEDB88320) */
    for (i = 0U; i < len; i++) {
        crc ^= (mr_uint32_t)data[i];
        for (bit = 0U; bit < 8U; bit++) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ 0xedb88320U;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc;
}
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */

static void xmux_cobs_enc_init(xmux_cobs_enc_t *enc, mr_uint8_t *dst,
                               mr_size_t cap) {
    /* Init encoder state */
    enc->dst = dst;
    enc->cap = cap;
    enc->code_idx = 0U;
    enc->out_idx = 1U;
    enc->code = 1U;
    enc->overflow = (cap < 2U) ? MR_TRUE : MR_FALSE;
}

static void xmux_cobs_enc_put(xmux_cobs_enc_t *enc, const mr_uint8_t *src,
                              mr_size_t len) {
    mr_uint8_t byte;
    mr_size_t i;

    /* Check overflow */
    if (enc->overflow) {
        return;
    }

    /* Encode COBS blocks */
    for (i = 0U; i < len; i++) {
        byte = src[i];
        if (byte == MR_XMUX_DELIMITER) {
            enc->dst[enc->code_idx] = enc->code;
            if (enc->out_idx >= enc->cap) {
                enc->overflow = MR_TRUE;
                return;
            }
            enc->code_idx = enc->out_idx++;
            enc->code = 1U;
        } else {
            if (enc->out_idx >= enc->cap) {
                enc->overflow = MR_TRUE;
                return;
            }
            enc->dst[enc->out_idx++] = byte;
            enc->code++;
            if (enc->code == 0xffU) {
                enc->dst[enc->code_idx] = 0xffU;
                if (enc->out_idx >= enc->cap) {
                    enc->overflow = MR_TRUE;
                    return;
                }
                enc->code_idx = enc->out_idx++;
                enc->code = 1U;
            }
        }
    }
}

static mr_size_t xmux_cobs_enc_finish(xmux_cobs_enc_t *enc) {
    /* Check overflow */
    if (enc->overflow) {
        return 0U;
    }

    /* Finish COBS frame */
    enc->dst[enc->code_idx] = enc->code;
    if (enc->out_idx >= enc->cap) {
        enc->overflow = MR_TRUE;
        return 0U;
    }
    enc->dst[enc->out_idx++] = MR_XMUX_DELIMITER;
    return enc->out_idx;
}

static mr_size_t xmux_encode_segments(mr_xmux_t *mux, mr_uint8_t ch_id,
                                      const mr_uint8_t *seg1, mr_size_t len1,
                                      const mr_uint8_t *seg2, mr_size_t len2) {
    mr_uint8_t crc_buf[MR_XMUX_CRC_MAX_SIZE];
    mr_uint8_t hdr[MR_XMUX_HEADER_SIZE];
    xmux_cobs_enc_t enc;
#if defined(MR_USE_MODULE_XMUX_CRC32)
    mr_uint32_t crc32;
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */
#if defined(MR_USE_MODULE_XMUX_CRC16)
    mr_uint16_t crc16;
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
    mr_size_t crc_len;

    /* Build frame header */
    hdr[0] = ch_id;
    hdr[1] = (mr_uint8_t)(mux->crc_mode & XMUX_FLAG_CRC_MASK);

    /* Encode header and payload */
    xmux_cobs_enc_init(&enc, mux->tx_buf, mux->tx_cap);
    xmux_cobs_enc_put(&enc, hdr, MR_XMUX_HEADER_SIZE);
    if (len1 > 0U) {
        xmux_cobs_enc_put(&enc, seg1, len1);
    }
    if (len2 > 0U) {
        xmux_cobs_enc_put(&enc, seg2, len2);
    }

    /* Build CRC trailer */
    crc_len = 0U;
#if defined(MR_USE_MODULE_XMUX_CRC16)
    if (mux->crc_mode == (mr_uint8_t)MR_XMUX_CRC_16) {
        crc16 = xmux_crc16_update(0xffffU, hdr, MR_XMUX_HEADER_SIZE);
        if (len1 > 0U) {
            crc16 = xmux_crc16_update(crc16, seg1, len1);
        }
        if (len2 > 0U) {
            crc16 = xmux_crc16_update(crc16, seg2, len2);
        }
        crc_buf[0] = (mr_uint8_t)(crc16 & 0xffU);
        crc_buf[1] = (mr_uint8_t)((crc16 >> 8U) & 0xffU);
        crc_len = 2U;
    }
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
#if defined(MR_USE_MODULE_XMUX_CRC32)
    if (mux->crc_mode == (mr_uint8_t)MR_XMUX_CRC_32) {
        crc32 = xmux_crc32_update(0xffffffffU, hdr, MR_XMUX_HEADER_SIZE);
        if (len1 > 0U) {
            crc32 = xmux_crc32_update(crc32, seg1, len1);
        }
        if (len2 > 0U) {
            crc32 = xmux_crc32_update(crc32, seg2, len2);
        }
        crc32 ^= 0xffffffffU;
        crc_buf[0] = (mr_uint8_t)(crc32 & 0xffU);
        crc_buf[1] = (mr_uint8_t)((crc32 >> 8U) & 0xffU);
        crc_buf[2] = (mr_uint8_t)((crc32 >> 16U) & 0xffU);
        crc_buf[3] = (mr_uint8_t)((crc32 >> 24U) & 0xffU);
        crc_len = 4U;
    }
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */

    /* Finish wire frame */
    if (crc_len > 0U) {
        xmux_cobs_enc_put(&enc, crc_buf, crc_len);
    }
    return xmux_cobs_enc_finish(&enc);
}

mr_err_t mr_xmux_tx_poll(mr_xmux_t *mux) {
    mr_xmux_ch_t *ch;
    mr_size_t slice_len, wire_len;
    mr_uint32_t n1, n2;
    void *seg1, *seg2;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Acquire TX ownership */
    if (mux->closing) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    if ((mux->tx_buf == MR_NULL) || (mux->tx_cap == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENOSYS;
    }
    if (mux->tx_active) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_EBUSY;
    }
    if (!mr_xmux_get(mux)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    mux->tx_active = MR_TRUE;

    /* Stage resync delimiter */
    if (mux->tx_resync && (mux->tx_len == 0U)) {
        mux->tx_buf[0] = MR_XMUX_DELIMITER;
        mux->tx_len = 1U;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Drive TX engine */
    while (1) {
        /* Resume wire frame */
        if (mux->tx_len > 0U) {
            ret = xmux_tx_drive(mux);
            if (ret == -MR_EAGAIN) {
                xmux_stat_inc(&mux->stats.tx_eagain);
                break;
            }
            if (ret != 0) {
                /* Lock */
                mask = mr_spinlock_lock_irqsave(&__xmux_lock);

                /* Drop failed frame */
                mux->stats.tx_err++;
                xmux_tx_discard(mux);

                /* Unlock */
                mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
                break;
            }

            /* Lock */
            mask = mr_spinlock_lock_irqsave(&__xmux_lock);

            /* Commit wire frame */
            if (mux->tx_resync) {
                mux->tx_resync = MR_FALSE;
            } else {
                mux->stats.tx_bytes += (mr_uint32_t)mux->tx_payload_len;
                mux->stats.tx_frames++;
            }
            mux->tx_payload_len = 0U;
            mux->tx_len = 0U;
            mux->tx_pos = 0U;

            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        }

        /* Pick TX channel */
        ch = xmux_pick_next_ch_or_idle(mux);
        if (ch == MR_NULL) {
            mr_xmux_put(mux);
            return 0;
        }

        /* Claim TX slice */
        seg1 = MR_NULL;
        seg2 = MR_NULL;
        n2 = 0U;
        n1 = mr_fifo_read_claim(
            &ch->tx_fifo, 0U, &seg1, (mr_uint32_t)mux->mtu);
        if (n1 < (mr_uint32_t)mux->mtu) {
            n2 = mr_fifo_read_claim(
                &ch->tx_fifo, n1, &seg2, (mr_uint32_t)mux->mtu - n1);
        }
        slice_len = (mr_size_t)n1 + (mr_size_t)n2;
        if (slice_len == 0U) {
            mr_xmux_ch_put(ch);
            continue;
        }

        /* Encode wire frame */
        wire_len = xmux_encode_segments(
            mux, ch->id, (const mr_uint8_t *)seg1, (mr_size_t)n1,
            (const mr_uint8_t *)seg2, (mr_size_t)n2);
        if (wire_len == 0U) {
            mr_xmux_ch_put(ch);
            ret = -MR_ERANGE;
            break;
        }

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xmux_lock);

        /* Commit TX slice */
        /* The frame already owns a copy in tx_buf before FIFO bytes advance. */
        mux->tx_payload_len = slice_len;
        mux->tx_len = wire_len;
        mux->tx_pos = 0U;
        mr_fifo_read_finish(&ch->tx_fifo, (mr_uint32_t)slice_len);

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        mr_xmux_ch_put(ch);
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Release TX ownership */
    mux->tx_active = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Put xmux */
    mr_xmux_put(mux);
    return ret;
}

mr_bool_t mr_xmux_tx_pending(mr_xmux_t *mux) {
    mr_xmux_ch_t *ch;
    mr_bool_t pending;
    mr_list_t *pos;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check staged TX */
    pending = (mux->tx_len > 0U) || mux->tx_resync;
    if (!pending) {
        /* Check channel queues */
        MR_LIST_FOR_EACH(pos, &mux->channels) {
            ch = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
            if ((ch->tx_fifo.capacity > 0U)
                && (!mr_fifo_is_empty(&ch->tx_fifo))) {
                pending = MR_TRUE;
                break;
            }
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return pending;
}

mr_err_t mr_xmux_tx_reset(mr_xmux_t *mux) {
    mr_xmux_ch_t *ch;
    mr_list_t *pos;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check TX state */
    if (mux->tx_active) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_EBUSY;
    }

    /* Reset TX state */
    xmux_tx_discard(mux);
    MR_LIST_FOR_EACH(pos, &mux->channels) {
        ch = MR_LIST_ENTRY(pos, mr_xmux_ch_t, list);
        if (ch->tx_fifo.capacity > 0U) {
            mr_fifo_reset(&ch->tx_fifo);
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

static void xmux_rx_dispatch(mr_xmux_t *mux) {
    mr_xmux_rx_default_entry_t *rx_default;
    mr_xmux_rx_entry_t *rx_entry;
    mr_xmux_ch_t *ch;
    mr_size_t payload_len, frame_len, crc_len;
    mr_uint8_t *frame;
#if defined(MR_USE_MODULE_XMUX_CRC32)
    mr_uint32_t crc32_expect, crc32_calc;
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */
#if defined(MR_USE_MODULE_XMUX_CRC16)
    mr_uint16_t crc16_expect, crc16_calc;
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
    void *ch_priv, *mux_priv;
    mr_uint8_t frame_crc, ch_id, flags;
    int mask;

    /* Get decoded frame */
    frame = mux->rx_buf;
    frame_len = mux->rx_len;

    /* Check frame header */
    if (frame_len < MR_XMUX_HEADER_SIZE) {
        xmux_stat_inc(&mux->stats.rx_frame_err);
        return;
    }
    ch_id = frame[0];
    flags = frame[1];
    if ((flags & (mr_uint8_t)(~XMUX_FLAG_CRC_MASK)) != 0U) {
        xmux_stat_inc(&mux->stats.rx_frame_err);
        return;
    }

    /* Check CRC mode */
    frame_crc = (mr_uint8_t)(flags & XMUX_FLAG_CRC_MASK);
    if (frame_crc > (mr_uint8_t)MR_XMUX_CRC_32) {
        xmux_stat_inc(&mux->stats.rx_frame_err);
        return;
    }
    if ((mux->crc_mode != (mr_uint8_t)MR_XMUX_CRC_NONE)
        && (frame_crc != mux->crc_mode)) {
        xmux_stat_inc(&mux->stats.rx_crc_err);
        return;
    }

    /* Get payload length */
    crc_len = xmux_crc_size(frame_crc);
    if (frame_len < (MR_XMUX_HEADER_SIZE + crc_len)) {
        xmux_stat_inc(&mux->stats.rx_frame_err);
        return;
    }
    payload_len = frame_len - MR_XMUX_HEADER_SIZE - crc_len;

    /* Check CRC trailer */
    if (frame_crc == (mr_uint8_t)MR_XMUX_CRC_16) {
#if defined(MR_USE_MODULE_XMUX_CRC16)
        crc16_calc = xmux_crc16_update(
            0xffffU, frame, MR_XMUX_HEADER_SIZE + payload_len);
        crc16_expect = (mr_uint16_t)frame[frame_len - 2U]
                     | (mr_uint16_t)((mr_uint16_t)frame[frame_len - 1U] << 8U);
        if (crc16_calc != crc16_expect) {
            xmux_stat_inc(&mux->stats.rx_crc_err);
            return;
        }
#else
        xmux_stat_inc(&mux->stats.rx_crc_err);
        return;
#endif /* defined(MR_USE_MODULE_XMUX_CRC16) */
    } else if (frame_crc == (mr_uint8_t)MR_XMUX_CRC_32) {
#if defined(MR_USE_MODULE_XMUX_CRC32)
        crc32_calc = xmux_crc32_update(
            0xffffffffU, frame, MR_XMUX_HEADER_SIZE + payload_len)
                   ^ 0xffffffffU;
        crc32_expect = (mr_uint32_t)frame[frame_len - 4U]
                     | ((mr_uint32_t)frame[frame_len - 3U] << 8U)
                     | ((mr_uint32_t)frame[frame_len - 2U] << 16U)
                     | ((mr_uint32_t)frame[frame_len - 1U] << 24U);
        if (crc32_calc != crc32_expect) {
            xmux_stat_inc(&mux->stats.rx_crc_err);
            return;
        }
#else
        xmux_stat_inc(&mux->stats.rx_crc_err);
        return;
#endif /* defined(MR_USE_MODULE_XMUX_CRC32) */
    }

    /* Init callback snapshot */
    rx_default = MR_NULL;
    rx_entry = MR_NULL;
    mux_priv = MR_NULL;
    ch_priv = MR_NULL;
    ch = MR_NULL;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Resolve RX callback */
    mux->stats.rx_frames++;
    mux->stats.rx_bytes += (mr_uint32_t)payload_len;
    if (!mux->closing) {
        ch = xmux_find_locked(mux, ch_id);
        /* Pin the channel while its callback runs outside the global lock. */
        if ((ch != MR_NULL) && mr_xmux_ch_get(ch)) {
            rx_entry = ch->rx_entry;
            ch_priv = ch->priv;
        } else {
            ch = MR_NULL;
            rx_default = mux->rx_default;
            mux_priv = mux->priv;
            if (rx_default == MR_NULL) {
                mux->stats.rx_drop++;
            }
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Call RX entry */
    if (ch != MR_NULL) {
        if (rx_entry != MR_NULL) {
            rx_entry(ch, &frame[MR_XMUX_HEADER_SIZE], payload_len, ch_priv);
        }
        mr_xmux_ch_put(ch);
    } else if (rx_default != MR_NULL) {
        rx_default(mux, ch_id, &frame[MR_XMUX_HEADER_SIZE], payload_len,
                   mux_priv);
    }
}

mr_err_t mr_xmux_input(mr_xmux_t *mux, const void *data, mr_size_t len) {
    const mr_uint8_t *bytes;
    mr_uint8_t byte;
    mr_size_t i;
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));
    if (len == 0U) {
        return 0;
    }
    if (data == MR_NULL) {
        return -MR_EINVAL;
    }
    bytes = (const mr_uint8_t *)data;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Acquire RX ownership */
    if (mux->closing) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    if ((mux->rx_buf == MR_NULL) || (mux->rx_cap == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENOSYS;
    }
    if (mux->rx_active) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_EBUSY;
    }
    if (!mr_xmux_get(mux)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_ENODEV;
    }
    mux->rx_active = MR_TRUE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Decode COBS stream */
    for (i = 0U; i < len; i++) {
        byte = bytes[i];
        if (mux->rx_state == XMUX_RX_IDLE) {
            /* Start frame */
            if (byte != MR_XMUX_DELIMITER) {
                mux->rx_state = XMUX_RX_IN_FRAME;
                mux->rx_len = 0U;
                mux->rx_block = byte;
                mux->rx_code = (mr_uint8_t)(byte - 1U);
            }
        } else if (mux->rx_state == XMUX_RX_ERROR) {
            /* Resync at delimiter */
            if (byte == MR_XMUX_DELIMITER) {
                mux->rx_state = XMUX_RX_IDLE;
                mux->rx_len = 0U;
            }
        } else if (byte == MR_XMUX_DELIMITER) {
            /* Complete frame */
            mux->rx_state = XMUX_RX_IDLE;
            if (mux->rx_code != 0U) {
                xmux_stat_inc(&mux->stats.rx_frame_err);
            } else {
                xmux_rx_dispatch(mux);
            }
            mux->rx_len = 0U;
        } else if (mux->rx_code > 0U) {
            /* Copy COBS literal */
            if (mux->rx_len >= mux->rx_cap) {
                xmux_stat_inc(&mux->stats.rx_overflow);
                mux->rx_state = XMUX_RX_ERROR;
            } else {
                mux->rx_buf[mux->rx_len++] = byte;
                mux->rx_code--;
            }
        } else {
            /* Start next COBS block */
            if (mux->rx_block < 0xffU) {
                if (mux->rx_len >= mux->rx_cap) {
                    xmux_stat_inc(&mux->stats.rx_overflow);
                    mux->rx_state = XMUX_RX_ERROR;
                    continue;
                }
                mux->rx_buf[mux->rx_len++] = 0x00U;
            }
            mux->rx_block = byte;
            mux->rx_code = (mr_uint8_t)(byte - 1U);
        }
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Release RX ownership */
    mux->rx_active = MR_FALSE;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Put xmux */
    mr_xmux_put(mux);
    return 0;
}

mr_err_t mr_xmux_rx_reset(mr_xmux_t *mux) {
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Check RX active state */
    if (mux->rx_active) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
        return -MR_EBUSY;
    }

    /* Reset RX parser */
    mux->rx_state = XMUX_RX_IDLE;
    mux->rx_len = 0U;
    mux->rx_code = 0U;
    mux->rx_block = 0U;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

mr_err_t mr_xmux_stats_get(mr_xmux_t *mux, mr_xmux_stats_t *stats) {
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));
    MR_ASSERT(stats != MR_NULL);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Copy xmux statistics */
    *stats = mux->stats;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

mr_err_t mr_xmux_stats_reset(mr_xmux_t *mux) {
    int mask;

    /* Check parameter */
    MR_ASSERT((mux != MR_NULL) && MR_OBJECT_IS_INITED(mux));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(mux, xmux));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Reset xmux statistics */
    mr_memset(&mux->stats, 0, sizeof(mux->stats));

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);
    return 0;
}

static void xmux_statik_release(mr_object_t *obj) {
    mr_xmux_t *mux;

    /* Get xmux */
    mux = MR_CONTAINER_OF(obj, mr_xmux_t, parent);

    /* Release xmux */
    xmux_detach_all(mux);
    mux->rx_default = MR_NULL;
    mux->tx_buf = MR_NULL;
    mux->rx_buf = MR_NULL;
    mux->ops = MR_NULL;
    mux->priv = MR_NULL;
}

static void xmux_ch_statik_release(mr_object_t *obj) {
    mr_xmux_ch_t *ch;
    int mask;

    /* Get channel */
    ch = MR_CONTAINER_OF(obj, mr_xmux_ch_t, parent);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xmux_lock);

    /* Detach channel */
    xmux_ch_detach(ch);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xmux_lock, mask);

    /* Clear channel */
    ch->rx_entry = MR_NULL;
    ch->priv = MR_NULL;
}
#endif /* defined(MR_USE_MODULE_XMUX) */