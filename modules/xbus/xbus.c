/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/modules/xbus/mr_xbus.h>
#if defined(MR_USE_MODULE_XBUS)
#include <mrX/kernel/mr_initcall.h>
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_malloc.h>
#include <mrX/libc/mr_string.h>
#if defined(MR_USE_MODULE_XBUS_TRACE)
#define MR_TRACE_TAG                    "xbus"
#endif /* defined(MR_USE_MODULE_XBUS_TRACE) */
#include <mrX/kernel/mr_trace.h>

/* XBus clazzes(static & dynamic) */
static void domain_statik_release(mr_object_t *obj);
static void domain_dynamic_release(mr_object_t *obj);
static void topic_statik_release(mr_object_t *obj);
static void topic_dynamic_release(mr_object_t *obj);
static void sub_statik_release(mr_object_t *obj);
static void sub_dynamic_release(mr_object_t *obj);
MR_CLAZZES_DEFINE(xbus_domain, domain_statik_release, domain_dynamic_release,
                  MR_NULL);
MR_CLAZZES_DEFINE(xbus_topic, topic_statik_release, topic_dynamic_release,
                  MR_NULL);
MR_CLAZZES_DEFINE(xbus_sub, sub_statik_release, sub_dynamic_release, MR_NULL);

/* XBus hash seed definition */
#define XBUS_HASH_SEED                  (5381U)

/* XBus stack collector capacity definition */
#define XBUS_TOPIC_REF_STACK_CAP        (4U)

/* XBus host domain name definition */
#define XBUS_HOST_DOMAIN_NAME           "host"

/* XBus domain flag definition */
#define XBUS_DOMAIN_F_REGISTERED        (1U << 0)
#define XBUS_DOMAIN_F_CLOSING           (1U << 1)

/* XBus topic flag definition */
#define XBUS_TOPIC_F_FIXED              MR_XBUS_TOPIC_FIXED
#define XBUS_TOPIC_F_STALE              (1U << 1)
#define XBUS_TOPIC_F_REGISTERED         (1U << 2)

/* XBus subscription flag definition */
#define XBUS_SUB_F_PUBLIC_MASK                                                 \
    (MR_XBUS_SUB_RETAIN | MR_XBUS_SUB_NOTIFY_RETAIN | MR_XBUS_SUB_OVERWRITE)
#define XBUS_SUB_F_QUEUE                (1U << 3)
#define XBUS_SUB_F_WILDCARD             (1U << 4)
#define XBUS_SUB_F_DETACHED             (1U << 5)
#define XBUS_SUB_F_REGISTERED           (1U << 6)

/* XBus binding flag definition */
#define XBUS_BIND_F_DIRTY               (1U << 0)

/* XBus inline name helper definition */
#if (MR_CFG_XBUS_INLINE_NAME_LEN > 0U)
#define XBUS_INAME_PTR(_obj)            ((_obj)->iname)
#define XBUS_INAME_CAP(_obj)            sizeof((_obj)->iname)
#define XBUS_FIND_SCRATCH_LEN           (MR_CFG_XBUS_INLINE_NAME_LEN * 2U)
#else
#define XBUS_INAME_PTR(_obj)            MR_NULL
#define XBUS_INAME_CAP(_obj)            (0U)
#define XBUS_FIND_SCRATCH_LEN           (32U)
#endif /* (MR_CFG_XBUS_INLINE_NAME_LEN > 0U) */

/* XBus inline data helper definition */
#if (MR_CFG_XBUS_INLINE_DATA_LEN > 0U)
#define XBUS_IDATA_PTR(_buf)            ((_buf)->idata)
#define XBUS_IDATA_CAP(_buf)            ((mr_uint16_t)sizeof((_buf)->idata))
#else
#define XBUS_IDATA_PTR(_buf)            MR_NULL
#define XBUS_IDATA_CAP(_buf)            (0U)
#endif /* (MR_CFG_XBUS_INLINE_DATA_LEN > 0U) */

/* XBus binding type */
typedef struct xbus_bind {
    mr_xbus_topic_t *topic;
    mr_xbus_sub_t *sub;
    mr_list_t topic_node;
    mr_list_t sub_node;
    mr_list_t dirty_node;
    mr_uint32_t last_seq;
    mr_uint16_t dropped;
    mr_uint8_t flags;
} xbus_bind_t;

/* XBus queue slot type */
typedef struct xbus_slot {
    mr_xbus_topic_t *topic;
    mr_tick_t stamp;
    mr_uint32_t seq;
    mr_uint16_t len;
    mr_uint8_t owner;
    mr_uint8_t flags;
} xbus_slot_t;

/* XBus variable-length queue slot buffer type */
typedef struct xbus_vbuf {
    mr_uint8_t *data;
    mr_uint16_t cap;
} xbus_vbuf_t;

/* XBus notify item type */
typedef struct xbus_notify_item {
    mr_xbus_sub_t *sub;
    mr_xbus_notify_t *notify;
    void *param;
} xbus_notify_item_t;

/* XBus notify list type */
typedef struct xbus_notify_list {
#if !defined(MR_CFG_XBUS_NOTIFY_STACK_CAP)
#define MR_CFG_XBUS_NOTIFY_STACK_CAP    (4U)
#endif /* !defined(MR_CFG_XBUS_NOTIFY_STACK_CAP) */
    xbus_notify_item_t stack[MR_CFG_XBUS_NOTIFY_STACK_CAP];
    xbus_notify_item_t *items;
    mr_size_t count;
    mr_size_t cap;
} xbus_notify_list_t;

/* XBus domain list */
static mr_list_t __xbus_domain_list = MR_LIST_INIT(&__xbus_domain_list);
/* XBus subscription list */
static mr_list_t __xbus_sub_list = MR_LIST_INIT(&__xbus_sub_list);
/* XBus topic buckets */
#if !defined(MR_CFG_XBUS_TOPIC_BUCKETS)
#define MR_CFG_XBUS_TOPIC_BUCKETS       (8U)
#endif /* !defined(MR_CFG_XBUS_TOPIC_BUCKETS) */
static mr_list_t __xbus_topic_buckets[MR_CFG_XBUS_TOPIC_BUCKETS];
#if !defined(MR_USE_MODULE_XBUS_MULTIUSER)
/* XBus built-in current domain */
static mr_xbus_domain_t *__xbus_current_domain = MR_NULL;
#endif /* !defined(MR_USE_MODULE_XBUS_MULTIUSER) */
/* XBus lock */
static mr_spinlock_t __xbus_lock = MR_SPINLOCK_INIT();
/* XBus domain ID bitmap */
static mr_xbus_acl_t __xbus_domain_bitmap = 0U;
/* XBus built-in host domain */
static mr_xbus_domain_t __xbus_host_domain;

static mr_uint32_t xbus_str_hash(const char *str, mr_uint16_t len) {
    mr_uint32_t hash;
    mr_uint16_t i;

    /* Compute djb2-xor hash */
    for (i = 0U, hash = XBUS_HASH_SEED; i < len; i++) {
        hash = ((hash << 5) + hash) ^ (mr_uint8_t)str[i];
    }
    return hash;
}

static mr_err_t xbus_str_alloc(const char **out_str, mr_uint16_t *out_len,
                               char *iname, mr_size_t iname_cap,
                               const char *str, mr_size_t len) {
    char *dst;

    /* Check length */
    if (len > MR_UINT16_MAX) {
        return -MR_EINVAL;
    }

    /* Select inline or dynamic string buffer */
    if (iname && (len < iname_cap)) {
        dst = iname;
    } else {
        dst = mr_malloc(len + 1U);
        if (!dst) {
            return -MR_ENOMEM;
        }
    }

    /* Copy string and terminate */
    if (len > 0U) {
        mr_memcpy(dst, str, len);
    }
    dst[len] = '\0';
    *out_str = dst;
    *out_len = (mr_uint16_t)len;
    return 0;
}

static void xbus_str_free(const char **str, mr_uint16_t *len,
                          const char *iname) {
    /* Free dynamic string buffer */
    if ((*str) && ((*str) != iname)) {
        mr_free((void *)(*str));
    }
    *str = MR_NULL;
    *len = 0U;
}

static void xbus_buf_init(mr_xbus_buf_t *buf) {
    /* Init inline buffer */
    buf->data = XBUS_IDATA_PTR(buf);
    buf->cap = XBUS_IDATA_CAP(buf);
    buf->len = 0U;
}

static void xbus_buf_free(mr_xbus_buf_t *buf) {
    /* Free dynamic buffer */
    if (buf->data && (buf->data != XBUS_IDATA_PTR(buf))) {
        mr_free(buf->data);
    }
    buf->data = XBUS_IDATA_PTR(buf);
    buf->cap = XBUS_IDATA_CAP(buf);
    buf->len = 0U;
}

static void xbus_buf_install(mr_xbus_buf_t *buf, mr_uint8_t *mem,
                             mr_uint16_t cap, mr_uint8_t **old_out) {
    /* Install larger buffer and preserve payload */
    *old_out = MR_NULL;
    if (cap > buf->cap) {
        if ((buf->len > 0U) && buf->data) {
            mr_memcpy(mem, buf->data, buf->len);
        }
        if (buf->data && (buf->data != XBUS_IDATA_PTR(buf))) {
            *old_out = buf->data;
        }
        buf->data = mem;
        buf->cap = cap;
    } else {
        /* Return unused buffer to caller */
        *old_out = mem;
    }
}

static xbus_slot_t *sub_slot(mr_xbus_sub_t *sub, mr_uint16_t idx) {
    /* Get queue slot header */
    return &((xbus_slot_t *)sub->u.queue.slots)[idx];
}

static xbus_vbuf_t *sub_vbuf(mr_xbus_sub_t *sub, mr_uint16_t idx) {
    xbus_slot_t *slots;

    /* Get variable-length descriptor after slot headers */
    slots = (xbus_slot_t *)sub->u.queue.slots;
    return &((xbus_vbuf_t *)(slots + sub->u.queue.depth))[idx];
}

static mr_uint8_t *sub_slot_data(mr_xbus_sub_t *sub, mr_uint16_t idx) {
    xbus_slot_t *slots;

    /* Return pool entry or variable-length buffer */
    if (sub->u.queue.msg_size > 0U) {
        slots = (xbus_slot_t *)sub->u.queue.slots;
        return ((mr_uint8_t *)(slots + sub->u.queue.depth))
             + ((mr_size_t)idx * sub->u.queue.msg_size);
    }
    return sub_vbuf(sub, idx)->data;
}

static void *sub_slots_alloc(mr_uint16_t depth, mr_uint16_t msg_size) {
    mr_size_t slots_bytes, extra_bytes, depth_sz, elem_size, zero_bytes;
    void *mem;

    /* Compute slot header size with overflow check */
    depth_sz = (mr_size_t)depth;
    if (depth_sz <= (MR_SIZE_MAX / sizeof(xbus_slot_t))) {
        slots_bytes = depth_sz * sizeof(xbus_slot_t);
    } else {
        return MR_NULL;
    }

    /* Compute payload pool or vbuf array size */
    elem_size = (msg_size > 0U) ? (mr_size_t)msg_size : sizeof(xbus_vbuf_t);
    if (depth_sz <= (MR_SIZE_MAX / elem_size)) {
        extra_bytes = depth_sz * elem_size;
    } else {
        return MR_NULL;
    }
    if (slots_bytes > (MR_SIZE_MAX - extra_bytes)) {
        return MR_NULL;
    }

    /* Allocate contiguous slot pool */
    mem = mr_malloc(slots_bytes + extra_bytes);
    if (!mem) {
        return MR_NULL;
    }

    /* Zero slot headers and vbuf descriptors */
    zero_bytes = (msg_size > 0U) ? slots_bytes : (slots_bytes + extra_bytes);
    mr_memset(mem, 0, zero_bytes);
    return mem;
}

static void sub_slots_free(void *mem, mr_uint16_t depth, mr_uint16_t msg_size) {
    xbus_slot_t *slots;
    xbus_vbuf_t *vbufs;
    mr_uint16_t i;

    /* Check parameter */
    if (!mem) {
        return;
    }

    /* Release queued references and buffers */
    slots = (xbus_slot_t *)mem;
    vbufs = (msg_size == 0U) ? (xbus_vbuf_t *)(slots + depth) : MR_NULL;
    for (i = 0U; i < depth; i++) {
        if (slots[i].topic) {
            mr_xbus_topic_put(slots[i].topic);
            slots[i].topic = MR_NULL;
        }
        if (vbufs && vbufs[i].data) {
            mr_free(vbufs[i].data);
            vbufs[i].data = MR_NULL;
        }
    }

    /* Free slot pool */
    mr_free(mem);
}

static void sub_queue_drain(mr_xbus_sub_t *sub, mr_xbus_topic_t **put_buf,
                            mr_size_t put_cap, mr_size_t *put_count) {
    xbus_slot_t *slot;

    /* Pop queued slots up to put_cap topic references */
    while (sub->u.queue.count > 0U) {
        slot = sub_slot(sub, sub->u.queue.head);
        if (slot->topic) {
            if (*put_count >= put_cap) {
                break;
            }
            put_buf[(*put_count)++] = slot->topic;
            slot->topic = MR_NULL;
        }
        slot->len = 0U;

        /* Advance ring head and shrink queued count */
        sub->u.queue.head
            = (mr_uint16_t)((sub->u.queue.head + 1U) % sub->u.queue.depth);
        sub->u.queue.count--;
    }

    /* Reset ring indices when queue is empty */
    if (sub->u.queue.count == 0U) {
        sub->u.queue.head = 0U;
        sub->u.queue.tail = 0U;
        sub->u.queue.pending_dropped = 0U;
    }
}

static void sub_queue_clear(mr_xbus_sub_t *sub) {
    mr_xbus_topic_t *puts[XBUS_TOPIC_REF_STACK_CAP];
    mr_size_t count, i;
    int mask;

    /* Drain in batches so puts happen outside lock */
    while (1) {
        count = 0U;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Stop when queue is unallocated or empty */
        if (((sub->flags & XBUS_SUB_F_QUEUE) == 0U) || (!sub->u.queue.slots)
            || (sub->u.queue.count == 0U)) {
            if ((sub->flags & XBUS_SUB_F_QUEUE) != 0U) {
                sub->u.queue.pending_dropped = 0U;
            }
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
            break;
        }

        /* Pop one batch of queued slots */
        sub_queue_drain(sub, puts, XBUS_TOPIC_REF_STACK_CAP, &count);

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Release topic references outside lock */
        for (i = 0U; i < count; i++) {
            mr_xbus_topic_put(puts[i]);
        }
    }
}

static mr_bool_t domain_name_valid(const char *name, mr_size_t *out_len) {
    mr_size_t len;
    char ch;

    /* Check parameter */
    if (!name) {
        return MR_FALSE;
    }

    /* Scan for forbidden separator and wildcard */
    for (len = 0U; name[len] != '\0'; len++) {
        ch = name[len];
        if ((ch == '/') || (ch == '*') || (ch == '?') || (ch == '#')) {
            return MR_FALSE;
        }
    }

    /* Reject empty, overlong, and dot-only names */
    if ((len == 0U) || (len > 0xffffU) || ((len == 1U) && (name[0] == '.'))
        || ((len == 2U) && (name[0] == '.') && (name[1] == '.'))) {
        return MR_FALSE;
    }

    /* Output length */
    if (out_len) {
        *out_len = len;
    }
    return MR_TRUE;
}

static mr_err_t xbus_path_validate(const char *path, mr_bool_t is_pattern,
                                   mr_bool_t *is_wildcard, mr_size_t *out_len) {
    const char *seg_start, *p;
    mr_bool_t has_wild;
    mr_size_t seg_len;
    mr_size_t i;
    char ch;

    /* Check parameter */
    if ((!path) || (path[0] == '\0')) {
        return -MR_EINVAL;
    }

    /* Skip optional leading slash */
    has_wild = MR_FALSE;
    p = (path[0] == '/') ? (path + 1) : path;
    if (*p == '\0') {
        return -MR_EINVAL;
    }

    /* Validate each path segment */
    while (*p != '\0') {
        seg_start = p;
        seg_len = 0U;
        while ((*p != '\0') && (*p != '/')) {
            ch = *p;
            if ((ch == '*') || (ch == '?') || (ch == '#')) {
                if (!is_pattern) {
                    return -MR_EINVAL;
                }
                has_wild = MR_TRUE;
            }
            p++;
            seg_len++;
        }

        /* Reject empty and dot segments */
        if ((seg_len == 0U) || ((seg_len == 1U) && (seg_start[0] == '.'))
            || ((seg_len == 2U) && (seg_start[0] == '.')
                && (seg_start[1] == '.'))) {
            return -MR_EINVAL;
        }

        /* '#' is only a standalone trailing segment */
        if (is_pattern) {
            for (i = 0U; i < seg_len; i++) {
                if ((seg_start[i] == '#')
                    && ((seg_len != 1U) || (*p != '\0'))) {
                    return -MR_EINVAL;
                }
            }
        }

        /* Skip separator and reject trailing slash */
        if (*p == '/') {
            p++;
            if (*p == '\0') {
                return -MR_EINVAL;
            }
        }
    }

    /* Output wildcard flag and path length */
    if (is_wildcard) {
        *is_wildcard = has_wild;
    }
    if (out_len) {
        *out_len = (mr_size_t)(p - path);
    }
    return 0;
}

static mr_err_t xbus_path_resolve(const mr_xbus_domain_t *domain,
                                  const char *raw_path, mr_bool_t is_pattern,
                                  const char **out_str, mr_uint16_t *out_len,
                                  mr_uint32_t *out_hash, char *iname,
                                  mr_size_t iname_cap,
                                  mr_bool_t *out_is_wildcard) {
    mr_size_t raw_len, full_len;
    mr_err_t ret;
    char *dst;

    /* Validate path syntax */
    ret = xbus_path_validate(raw_path, is_pattern, out_is_wildcard, &raw_len);
    if (ret != 0) {
        return ret;
    }

    /* Copy absolute path directly */
    if (raw_path[0] == '/') {
        ret = xbus_str_alloc(out_str, out_len, iname, iname_cap, raw_path,
                             raw_len);
        if ((ret == 0) && out_hash) {
            *out_hash = xbus_str_hash(*out_str, *out_len);
        }
        return ret;
    }

    /* Check domain for relative path */
    if (!domain) {
        return -MR_EINVAL;
    }

    /* Compute "/<domain>/<path>" length */
    full_len = 1U + (mr_size_t)domain->name_len + 1U + raw_len;
    if (full_len > 0xffffU) {
        return -MR_EINVAL;
    }

    /* Select inline or dynamic destination buffer */
    if (iname && (full_len < iname_cap)) {
        dst = iname;
    } else {
        dst = mr_malloc(full_len + 1U);
        if (!dst) {
            return -MR_ENOMEM;
        }
    }

    /* Format normalized absolute path */
    dst[0] = '/';
    mr_memcpy(dst + 1U, domain->name, domain->name_len);
    dst[1U + domain->name_len] = '/';
    mr_memcpy(dst + 2U + domain->name_len, raw_path, raw_len);
    dst[full_len] = '\0';

    /* Output path and hash */
    *out_str = dst;
    *out_len = (mr_uint16_t)full_len;
    if (out_hash) {
        *out_hash = xbus_str_hash(dst, (mr_uint16_t)full_len);
    }
    return 0;
}

static mr_bool_t xbus_segment_match(const char *pat, const char *pat_end,
                                    const char *str, const char *str_end) {
    const char *star_pat, *star_str;

    /* Match single segment with '?' and '*' wildcards */
    star_pat = MR_NULL;
    star_str = MR_NULL;
    while (str < str_end) {
        if ((pat < pat_end) && ((*pat == '?') || (*pat == *str))) {
            pat++;
            str++;
        } else if ((pat < pat_end) && (*pat == '*')) {
            star_pat = pat++;
            star_str = str;
        } else if (star_pat != MR_NULL) {
            pat = star_pat + 1;
            str = ++star_str;
        } else {
            return MR_FALSE;
        }
    }

    /* Consume trailing '*' wildcards */
    while ((pat < pat_end) && (*pat == '*')) {
        pat++;
    }
    return (pat == pat_end) ? MR_TRUE : MR_FALSE;
}

static mr_bool_t xbus_pattern_match(const char *pat, const char *str) {
    const char *ps, *pe, *ss, *se;

    /* Check normalized leading slash */
    if ((!pat) || (!str) || (*pat != '/') || (*str != '/')) {
        return MR_FALSE;
    }

    /* Match pattern segment by segment */
    ps = pat + 1;
    ss = str + 1;
    while (1) {
        /* '#' matches all remaining segments */
        if ((ps[0] == '#') && (ps[1] == '\0')) {
            return MR_TRUE;
        }
        if ((*ps == '\0') && (*ss == '\0')) {
            return MR_TRUE;
        }
        if ((*ps == '\0') || (*ss == '\0')) {
            return MR_FALSE;
        }

        /* Find end of current pattern and topic segments */
        pe = ps;
        while ((*pe != '\0') && (*pe != '/')) {
            pe++;
        }
        se = ss;
        while ((*se != '\0') && (*se != '/')) {
            se++;
        }

        /* Compare segments */
        if (!xbus_segment_match(ps, pe, ss, se)) {
            return MR_FALSE;
        }

        /* Advance to next segment */
        ps = (*pe == '/') ? (pe + 1) : pe;
        ss = (*se == '/') ? (se + 1) : se;
    }
}

static void xbus_notify_list_init(xbus_notify_list_t *list) {
    /* Init notify collector on stack buffer */
    list->cap = MR_CFG_XBUS_NOTIFY_STACK_CAP;
    list->items = list->stack;
    list->count = 0U;
}

static void xbus_notify_list_free(xbus_notify_list_t *list) {
    /* Free heap collector buffer if allocated */
    if (list->items != list->stack) {
        mr_free(list->items);
    }
    list->cap = MR_CFG_XBUS_NOTIFY_STACK_CAP;
    list->items = list->stack;
    list->count = 0U;
}

static mr_err_t xbus_notify_list_reserve(xbus_notify_list_t *list,
                                         mr_size_t need) {
    xbus_notify_item_t *new_items;
    mr_size_t size;

    /* Keep existing buffer when capacity is sufficient */
    if (need <= list->cap) {
        return 0;
    }
    if (need > (MR_SIZE_MAX / sizeof(xbus_notify_item_t))) {
        return -MR_ENOMEM;
    }

    /* Allocate larger collector outside lock */
    new_items = mr_malloc(need * sizeof(xbus_notify_item_t));
    if (!new_items) {
        return -MR_ENOMEM;
    }

    /* Preserve any already-collected entries */
    if (list->count > 0U) {
        size = list->count * sizeof(xbus_notify_item_t);
        mr_memcpy(new_items, list->items, size);
    }
    if (list->items != list->stack) {
        mr_free(list->items);
    }
    list->items = new_items;
    list->cap = need;
    return 0;
}

static void xbus_notify_list_push(xbus_notify_list_t *list,
                                  mr_xbus_sub_t *sub) {
    mr_size_t i;

    /* Skip when no callback or collector is full */
    if ((!sub->notify) || (list->count >= list->cap)) {
        return;
    }

    /* Deduplicate subscription within current wave */
    for (i = 0U; i < list->count; i++) {
        if (list->items[i].sub == sub) {
            return;
        }
    }

    /* Get sub reference for unlocked callback */
    if (!mr_xbus_sub_get(sub)) {
        return;
    }

    /* Append notify entry */
    list->items[list->count].sub = sub;
    list->items[list->count].notify = sub->notify;
    list->items[list->count].param = sub->param;
    list->count++;
}

static void xbus_notify_list_flush(xbus_notify_list_t *list) {
    mr_size_t i;

    /* Call notify callbacks and put subscriptions */
    for (i = 0U; i < list->count; i++) {
        list->items[i].notify(list->items[i].sub, list->items[i].param);
        mr_xbus_sub_put(list->items[i].sub);
    }

    /* Reset collector and free heap buffer if allocated */
    xbus_notify_list_free(list);
}

static mr_xbus_domain_t *domain_find(const char *name, mr_uint16_t len) {
    mr_xbus_domain_t *dom;
    mr_list_t *pos;

    /* Search domain list by exact length and bytes */
    MR_LIST_FOR_EACH(pos, &__xbus_domain_list) {
        dom = MR_LIST_ENTRY(pos, mr_xbus_domain_t, node);
        if ((dom->name_len == len) && (mr_memcmp(dom->name, name, len) == 0)) {
            return dom;
        }
    }
    return MR_NULL;
}

static mr_xbus_domain_t *domain_resolve(mr_xbus_domain_t *domain) {
    /* Fall back to current domain when MR_NULL */
    if (domain != MR_NULL) {
        return domain;
    }
    return mr_xbus_domain_current();
}

static mr_list_t *topic_bucket(mr_uint32_t hash) {
    /* Select bucket by hash modulo bucket count */
    return &__xbus_topic_buckets[hash % MR_CFG_XBUS_TOPIC_BUCKETS];
}

static mr_xbus_topic_t *topic_find(const char *name, mr_uint16_t len,
                                   mr_uint32_t hash) {
    mr_xbus_topic_t *topic;
    mr_list_t *bucket;
    mr_list_t *pos;

    /* Search bucket by hash and full path */
    bucket = topic_bucket(hash);
    MR_LIST_FOR_EACH(pos, bucket) {
        topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
        if ((topic->name.hash == hash) && (topic->name.len == len)
            && (mr_memcmp(topic->name.str, name, len) == 0)) {
            return topic;
        }
    }
    return MR_NULL;
}

static xbus_bind_t *bind_find(mr_xbus_sub_t *sub, mr_xbus_topic_t *topic) {
    xbus_bind_t *bind;
    mr_list_t *pos;

    /* Search subscription bindings for target topic */
    MR_LIST_FOR_EACH(pos, &sub->binds) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, sub_node);
        if (bind->topic == topic) {
            return bind;
        }
    }
    return MR_NULL;
}

static mr_bool_t sub_is_active(const mr_xbus_sub_t *sub) {
    /* Check subscription and owning domain are active */
    if ((sub->flags & XBUS_SUB_F_REGISTERED) == 0U) {
        return MR_FALSE;
    }
    if ((sub->flags & XBUS_SUB_F_DETACHED) != 0U) {
        return MR_FALSE;
    }
    if ((sub->domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U) {
        return MR_FALSE;
    }
    return MR_TRUE;
}

static mr_bool_t sub_matches_topic(const mr_xbus_sub_t *sub,
                                   const mr_xbus_topic_t *topic) {
    /* Enforce domain registration and read ACL */
    if (((sub->domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U)
        || ((topic->read_mask & MR_XBUS_ACL_DOMAIN(sub->domain)) == 0U)) {
        return MR_FALSE;
    }

    /* Compare exact path or wildcard pattern */
    if ((sub->flags & XBUS_SUB_F_WILDCARD) == 0U) {
        if (sub->pattern_len != topic->name.len) {
            return MR_FALSE;
        }
        if (mr_memcmp(sub->pattern, topic->name.str, topic->name.len) != 0) {
            return MR_FALSE;
        }
        return MR_TRUE;
    }
    return xbus_pattern_match(sub->pattern, topic->name.str);
}

static void bind_attach(xbus_bind_t *bind, mr_xbus_topic_t *topic,
                        mr_xbus_sub_t *sub, xbus_notify_list_t *nlist) {
    /* Init binding */
    mr_list_init(&bind->topic_node);
    mr_list_init(&bind->sub_node);
    mr_list_init(&bind->dirty_node);
    bind->topic = topic;
    bind->sub = sub;
    bind->last_seq = 0U;
    bind->dropped = 0U;
    bind->flags = 0U;

    /* Link binding to topic and subscription */
    mr_list_add(&topic->binds, &bind->topic_node);
    mr_list_add(&sub->binds, &bind->sub_node);

    /* Deliver retained STATE snapshot */
    if (((sub->flags & XBUS_SUB_F_QUEUE) == 0U)
        && ((sub->flags & MR_XBUS_SUB_RETAIN) != 0U) && (topic->seq != 0U)) {
        mr_list_add(&sub->u.state.dirty_list, &bind->dirty_node);
        bind->flags |= XBUS_BIND_F_DIRTY;
        sub->u.state.dirty_count++;
        if (nlist && ((sub->flags & MR_XBUS_SUB_NOTIFY_RETAIN) != 0U)) {
            xbus_notify_list_push(nlist, sub);
        }
    }
}

static void bind_detach(xbus_bind_t *bind, mr_list_t *free_list) {
    mr_xbus_sub_t *sub;

    /* Remove from STATE dirty list */
    if ((bind->flags & XBUS_BIND_F_DIRTY) != 0U) {
        bind->flags &= (mr_uint8_t)(~XBUS_BIND_F_DIRTY);
        mr_list_del(&bind->dirty_node);
        sub = bind->sub;

        /* Update STATE subscriber dirty count */
        if (sub && ((sub->flags & XBUS_SUB_F_QUEUE) == 0U)
            && (sub->u.state.dirty_count > 0U)) {
            sub->u.state.dirty_count--;
        }
    }

    /* Unlink from topic and subscription */
    mr_list_del(&bind->topic_node);
    mr_list_del(&bind->sub_node);
    bind->topic = MR_NULL;
    bind->sub = MR_NULL;

    /* Defer heap free until lock is released */
    if (free_list) {
        mr_list_add(free_list, &bind->sub_node);
    }
}

static void bind_list_free(mr_list_t *free_list) {
    mr_list_t *pos, *next;
    xbus_bind_t *bind;

    /* Free all deferred binding nodes */
    MR_LIST_FOR_EACH_SAFE(pos, next, free_list) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, sub_node);
        mr_list_del(&bind->sub_node);
        mr_free(bind);
    }
}

static mr_err_t topic_sync_subs(mr_xbus_topic_t *topic) {
    mr_xbus_sub_t *sub, *target_sub;
    xbus_bind_t *bind, *new_bind;
    xbus_notify_list_t nlist;
    mr_list_t *pos, *next;
    mr_list_t free_list;
    mr_size_t new_cap;
    int mask;

    /* Init collectors */
    xbus_notify_list_init(&nlist);
    /* Init free binding list */
    mr_list_init(&free_list);

    /* Drain all matching subscriptions */
    while (1) {
        target_sub = MR_NULL;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Stop if topic was unregistered */
        if ((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
            break;
        }

        /* Detach inactive or ACL-forbidden bindings */
        MR_LIST_FOR_EACH_SAFE(pos, next, &topic->binds) {
            bind = MR_LIST_ENTRY(pos, xbus_bind_t, topic_node);
            if ((!sub_is_active(bind->sub))
                || (!sub_matches_topic(bind->sub, topic))) {
                bind_detach(bind, &free_list);
            }
        }

        /* Find next unbound matching subscription */
        MR_LIST_FOR_EACH(pos, &__xbus_sub_list) {
            sub = MR_LIST_ENTRY(pos, mr_xbus_sub_t, bus_node);
            if ((!sub_is_active(sub)) || (!sub_matches_topic(sub, topic))) {
                continue;
            }
            if (bind_find(sub, topic) != MR_NULL) {
                continue;
            }
            if (mr_xbus_sub_get(sub) != MR_NULL) {
                target_sub = sub;
                break;
            }
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Stop if no more matching subscription to bind */
        if (!target_sub) {
            break;
        }

        /* Allocate binding outside lock */
        new_bind = mr_malloc(sizeof(xbus_bind_t));
        if (!new_bind) {
            mr_xbus_sub_put(target_sub);
            bind_list_free(&free_list);
            xbus_notify_list_flush(&nlist);
            return -MR_ENOMEM;
        }

        /* Grow notify collector outside lock if full */
        if (nlist.count >= nlist.cap) {
            new_cap = (nlist.cap <= (MR_SIZE_MAX / 2U)) ? (nlist.cap * 2U)
                                                        : nlist.cap;
            if (new_cap > nlist.cap) {
                xbus_notify_list_reserve(&nlist, new_cap);
            }
        }

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Re-validate and attach binding */
        if (((topic->flags & XBUS_TOPIC_F_REGISTERED) != 0U)
            && sub_is_active(target_sub) && sub_matches_topic(target_sub, topic)
            && (!bind_find(target_sub, topic))) {
            bind_attach(new_bind, topic, target_sub, &nlist);
            new_bind = MR_NULL;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Free unused binding and put subscription */
        if (new_bind) {
            mr_free(new_bind);
        }
        mr_xbus_sub_put(target_sub);
    }

    /* Free detached bindings and flush notifications */
    bind_list_free(&free_list);
    xbus_notify_list_flush(&nlist);
    return 0;
}

static mr_err_t sub_sync_topics(mr_xbus_sub_t *sub) {
    mr_xbus_topic_t *topic, *target_topic;
    xbus_notify_list_t nlist;
    xbus_bind_t *new_bind;
    mr_uint32_t hash, b;
    mr_list_t *pos;
    int mask;

    /* Init notify collector */
    xbus_notify_list_init(&nlist);

    /* Init hash for exact patterns */
    if ((sub->flags & XBUS_SUB_F_WILDCARD) == 0U) {
        hash = xbus_str_hash(sub->pattern, sub->pattern_len);
    } else {
        hash = 0U;
    }

    /* Drain all matching topics */
    while (1) {
        target_topic = MR_NULL;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Stop if subscription is no longer active */
        if (!sub_is_active(sub)) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
            break;
        }

        /* Find next unbound matching topic */
        if ((sub->flags & XBUS_SUB_F_WILDCARD) == 0U) {
            topic = topic_find(sub->pattern, sub->pattern_len, hash);
            if (topic && ((topic->flags & XBUS_TOPIC_F_REGISTERED) != 0U)
                && sub_matches_topic(sub, topic) && (!bind_find(sub, topic))
                && mr_xbus_topic_get(topic)) {
                target_topic = topic;
            }
        } else {
            for (b = 0U; (b < MR_CFG_XBUS_TOPIC_BUCKETS) && (!target_topic);
                 b++) {
                MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
                    topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
                    if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
                        || (!sub_matches_topic(sub, topic))) {
                        continue;
                    }
                    if (bind_find(sub, topic) != MR_NULL) {
                        continue;
                    }
                    if (mr_xbus_topic_get(topic) != MR_NULL) {
                        target_topic = topic;
                        break;
                    }
                }
            }
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Stop if no more matching topic to bind */
        if (!target_topic) {
            break;
        }

        /* Allocate binding outside lock */
        new_bind = mr_malloc(sizeof(xbus_bind_t));
        if (!new_bind) {
            mr_xbus_topic_put(target_topic);
            xbus_notify_list_flush(&nlist);
            return -MR_ENOMEM;
        }

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Re-validate and attach binding */
        if (sub_is_active(sub)
            && ((target_topic->flags & XBUS_TOPIC_F_REGISTERED) != 0U)
            && sub_matches_topic(sub, target_topic)
            && (!bind_find(sub, target_topic))) {
            bind_attach(new_bind, target_topic, sub, &nlist);
            new_bind = MR_NULL;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Free unused binding */
        if (new_bind) {
            mr_free(new_bind);
        }

        /* Release topic reference */
        mr_xbus_topic_put(target_topic);

        /* Exact patterns match a single topic */
        if ((sub->flags & XBUS_SUB_F_WILDCARD) == 0U) {
            break;
        }
    }

    /* Flush notifications */
    xbus_notify_list_flush(&nlist);
    return 0;
}

static mr_err_t domain_init(mr_xbus_domain_t *domain, const mr_clazz_t *clazz,
                            const char *name) {
    mr_uint8_t id;
    mr_size_t len;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    if (!domain_name_valid(name, &len)) {
        return -MR_EINVAL;
    }

    /* Init domain storage */
    domain->name = MR_NULL;
    domain->name_len = 0U;
    ret = xbus_str_alloc(&domain->name, &domain->name_len,
                         XBUS_INAME_PTR(domain), XBUS_INAME_CAP(domain), name,
                         len);
    if (ret != 0) {
        return ret;
    }
    mr_list_init(&domain->node);
    mr_list_init(&domain->subs);
    domain->id = 0U;
    domain->flags = 0U;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Reject duplicate domain name */
    if (domain_find(domain->name, domain->name_len) != MR_NULL) {
        ret = -MR_EEXIST;
        goto _exit;
    }

    /* Allocate lowest free domain ID */
    for (id = 0U; id < MR_CFG_XBUS_DOMAIN_MAX; id++) {
        if ((__xbus_domain_bitmap & ((mr_xbus_acl_t)1U << id)) == 0U) {
            break;
        }
    }
    if (id >= MR_CFG_XBUS_DOMAIN_MAX) {
        ret = -MR_ENOMEM;
        goto _exit;
    }

    /* Init object before publishing to registry */
    ret = mr_object_init((mr_object_t *)domain, clazz);
    if (ret != 0) {
        goto _exit;
    }

    /* Register domain */
    __xbus_domain_bitmap |= (mr_xbus_acl_t)(1U << id);
    mr_list_add(&__xbus_domain_list, &domain->node);
    domain->flags = XBUS_DOMAIN_F_REGISTERED;
    domain->id = id;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Free domain name */
    xbus_str_free(&domain->name, &domain->name_len, XBUS_INAME_PTR(domain));
    return ret;
}

static mr_err_t domain_reset(mr_xbus_domain_t *domain,
                             mr_bool_t allow_closing) {
    mr_xbus_sub_t *sub, *target_sub;
    mr_list_t *pos, *next, *bpos;
    xbus_notify_list_t nlist;
    mr_xbus_topic_t *topic;
    mr_uint8_t valid_mask;
    mr_list_t free_list;
    xbus_bind_t *bind;
    mr_size_t need;
    mr_uint32_t b;
    int mask;

    /* Build accepted state mask by closing permission */
    if (allow_closing) {
        valid_mask = XBUS_DOMAIN_F_REGISTERED | XBUS_DOMAIN_F_CLOSING;
    } else {
        valid_mask = XBUS_DOMAIN_F_REGISTERED;
    }

    /* Detach and drain domain subscriptions */
    /* Drain all matching subscriptions */
    while (1) {
        target_sub = MR_NULL;

        /* Init free binding list */
        mr_list_init(&free_list);

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Validate domain registration state */
        if ((domain->flags & valid_mask) == 0U) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
            return -MR_ENOENT;
        }

        /* Detach one subscription per pass */
        MR_LIST_FOR_EACH(pos, &domain->subs) {
            sub = MR_LIST_ENTRY(pos, mr_xbus_sub_t, domain_node);
            if ((sub->flags & XBUS_SUB_F_DETACHED) != 0U) {
                continue;
            }
            sub->flags |= XBUS_SUB_F_DETACHED;
            MR_LIST_FOR_EACH_SAFE(bpos, next, &sub->binds) {
                bind = MR_LIST_ENTRY(bpos, xbus_bind_t, sub_node);
                bind_detach(bind, &free_list);
            }
            if (mr_xbus_sub_get(sub) != MR_NULL) {
                target_sub = sub;
            }
            break;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        bind_list_free(&free_list);

        /* Stop when all subscriptions are detached */
        if (!target_sub) {
            break;
        }
        sub_queue_clear(target_sub);
        mr_xbus_sub_put(target_sub);
    }

    /* Size collector for STATE subscribers */
    xbus_notify_list_init(&nlist);
    while (1) {
        /* Recount collector size */
        need = 0U;

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Re-validate registration before marking stale */
        if ((domain->flags & valid_mask) == 0U) {
            goto _exit;
        }

        /* Count bindings to notify */
        for (b = 0U; b < MR_CFG_XBUS_TOPIC_BUCKETS; b++) {
            MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
                /* Skip topics not published by domain */
                topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
                if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
                    || (topic->seq == 0U) || (topic->owner != domain->id)) {
                    continue;
                }
                MR_LIST_FOR_EACH(bpos, &topic->binds) {
                    need++;
                }
            }
        }
        /* Collector capacity is sufficient */
        if (need <= nlist.cap) {
            break;
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Reserve larger collector; fall back to current capacity on OOM */
        if (xbus_notify_list_reserve(&nlist, need) != 0) {
            /* Lock */
            mask = mr_spinlock_lock_irqsave(&__xbus_lock);

            /* Re-validate registration */
            if ((domain->flags & valid_mask) == 0U) {
                goto _exit;
            }
            break;
        }
    }

    /* Mark topics published by this domain stale */
    for (b = 0U; b < MR_CFG_XBUS_TOPIC_BUCKETS; b++) {
        MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
            /* Skip topics not published by domain */
            topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
            if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
                || (topic->seq == 0U) || (topic->owner != domain->id)) {
                continue;
            }

            /* Mark the topic stale for pullers */
            topic->flags |= XBUS_TOPIC_F_STALE;

            /* Notify remaining STATE subscribers of staleness */
            MR_LIST_FOR_EACH(bpos, &topic->binds) {
                bind = MR_LIST_ENTRY(bpos, xbus_bind_t, topic_node);
                sub = bind->sub;
                if ((!sub_is_active(sub))
                    || ((sub->flags & XBUS_SUB_F_QUEUE) != 0U)) {
                    continue;
                }
                if ((bind->flags & XBUS_BIND_F_DIRTY) == 0U) {
                    bind->flags |= XBUS_BIND_F_DIRTY;
                    mr_list_add(&sub->u.state.dirty_list, &bind->dirty_node);
                    sub->u.state.dirty_count++;
                }
                xbus_notify_list_push(&nlist, sub);
            }
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Trace domain reset */
    MR_TRACE_EVENT("reset", domain->id);

    /* Flush notifications outside lock */
    xbus_notify_list_flush(&nlist);
    return 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Release heap collector */
    xbus_notify_list_free(&nlist);
    return -MR_ENOENT;
}

static void topic_default_acl(const mr_xbus_name_t *name,
                              mr_xbus_acl_t *read_mask,
                              mr_xbus_acl_t *write_mask) {
    mr_xbus_domain_t *dom;
    const char *seg;
    mr_uint16_t len;

    /* Skip leading slash and measure top-level segment */
    for (seg = name->str + 1, len = 0U; (seg[len] != '\0') && (seg[len] != '/');
         len++) {
    }

    /* Derive ACL from domain prefix or shared namespace */
    dom = domain_find(seg, len);
    if (dom) {
        if (dom->id == MR_XBUS_DOMAIN_HOST_ID) {
            *write_mask = (mr_xbus_acl_t)(1U << MR_XBUS_DOMAIN_HOST_ID);
            *read_mask = MR_XBUS_ACL_ALL;
        } else {
            *write_mask = MR_XBUS_ACL_DOMAIN(dom);
            *read_mask = MR_XBUS_ACL_DOMAIN(dom);
        }
        return;
    }

    /* Default shared namespace ACL */
    *read_mask = MR_XBUS_ACL_ALL;
    *write_mask = MR_XBUS_ACL_ALL;
}

static mr_err_t topic_init(mr_xbus_topic_t *topic, const mr_clazz_t *clazz,
                           const char *path,
                           const mr_xbus_topic_config_t *config) {
    mr_xbus_acl_t read_mask, write_mask;
    mr_uint16_t max_size, type_id;
    mr_xbus_domain_t *domain;
    mr_uint8_t config_flags;
    mr_uint8_t *pre_buf;
    mr_err_t ret;
    int mask;

    /* Get current domain */
    domain = mr_xbus_domain_current();
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Load topic configuration */
    write_mask = MR_XBUS_ACL_NONE;
    read_mask = MR_XBUS_ACL_NONE;
    config_flags = 0U;
    pre_buf = MR_NULL;
    max_size = 0U;
    type_id = 0U;
    if (config) {
        config_flags = (mr_uint8_t)(config->flags & XBUS_TOPIC_F_FIXED);
        write_mask = config->write_mask;
        read_mask = config->read_mask;
        max_size = config->max_size;
        type_id = config->type_id;
    }

    /* Pre-allocate payload buffer outside lock */
    if (max_size > MR_CFG_XBUS_INLINE_DATA_LEN) {
        pre_buf = mr_malloc(max_size);
        if (!pre_buf) {
            return -MR_ENOMEM;
        }
    }

    /* Init topic storage */
    ret = xbus_path_resolve(domain, path, MR_FALSE, &topic->name.str,
                            &topic->name.len, &topic->name.hash,
                            XBUS_INAME_PTR(topic), XBUS_INAME_CAP(topic),
                            MR_NULL);
    if (ret != 0) {
        if (pre_buf) {
            mr_free(pre_buf);
        }
        return ret;
    }
    xbus_buf_init(&topic->buf);
    if (pre_buf) {
        topic->buf.data = pre_buf;
        topic->buf.cap = max_size;
    }
    mr_list_init(&topic->hash_node);
    mr_list_init(&topic->binds);
    topic->stamp = 0U;
    topic->seq = 0U;
    topic->max_size = max_size;
    topic->type_id = type_id;
    topic->owner = domain->id;
    topic->flags = config_flags;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Ensure owning domain is still registered */
    if ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U) {
        ret = -MR_ENOENT;
        goto _exit;
    }

    /* Reject duplicate topic name */
    if (topic_find(topic->name.str, topic->name.len, topic->name.hash)
        != MR_NULL) {
        ret = -MR_EEXIST;
        goto _exit;
    }

    /* Apply explicit or prefix-derived ACL */
    if ((read_mask == MR_XBUS_ACL_NONE) && (write_mask == MR_XBUS_ACL_NONE)) {
        topic_default_acl(&topic->name, &read_mask, &write_mask);
    }
    topic->read_mask = read_mask;
    topic->write_mask = write_mask;

    /* Init object before exposing in registry */
    ret = mr_object_init((mr_object_t *)topic, clazz);
    if (ret != 0) {
        goto _exit;
    }

    /* Register topic */
    mr_list_add(topic_bucket(topic->name.hash), &topic->hash_node);
    topic->flags |= XBUS_TOPIC_F_REGISTERED;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return 0;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Free topic buffer and name */
    xbus_buf_free(&topic->buf);
    xbus_str_free(&topic->name.str, &topic->name.len, XBUS_INAME_PTR(topic));
    return ret;
}

static mr_xbus_sub_t *sub_queue_grow_find(mr_xbus_topic_t *topic,
                                          mr_uint16_t len,
                                          mr_uint16_t *slot_idx) {
    mr_xbus_sub_t *sub;
    xbus_vbuf_t *vbuf;
    xbus_bind_t *bind;
    mr_uint16_t idx;
    mr_list_t *pos;

    /* Find QUEUE subscriber needing larger tail slot */
    MR_LIST_FOR_EACH(pos, &topic->binds) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, topic_node);
        sub = bind->sub;

        /* Skip inactive, non-QUEUE or fixed-size subscribers */
        if ((!sub_is_active(sub)) || ((sub->flags & XBUS_SUB_F_QUEUE) == 0U)
            || (sub->u.queue.msg_size > 0U)) {
            continue;
        }

        /* Skip ACL-forbidden subscribers */
        if ((topic->read_mask & MR_XBUS_ACL_DOMAIN(sub->domain)) == 0U) {
            continue;
        }

        /* Skip full queues without overwrite */
        if ((sub->u.queue.count == sub->u.queue.depth)
            && ((sub->flags & MR_XBUS_SUB_OVERWRITE) == 0U)) {
            continue;
        }

        /* Return subscriber with undersized tail slot */
        idx = sub->u.queue.tail;
        vbuf = sub_vbuf(sub, idx);
        if ((vbuf->cap < len) && mr_xbus_sub_get(sub)) {
            *slot_idx = idx;
            return sub;
        }
    }
    return MR_NULL;
}

static void sub_queue_enqueue(mr_xbus_sub_t *sub, mr_xbus_topic_t *topic,
                              const void *data, mr_uint16_t len,
                              mr_xbus_topic_t **overwritten,
                              mr_size_t overwritten_cap,
                              mr_size_t *overwritten_cnt,
                              xbus_notify_list_t *nlist) {
    mr_uint16_t store_len;
    mr_uint8_t *slot_dst;
    xbus_slot_t *slot;

    /* Drop newest or overwrite oldest when full */
    if (sub->u.queue.count == sub->u.queue.depth) {
        if ((sub->flags & MR_XBUS_SUB_OVERWRITE) == 0U) {
            if (sub->u.queue.pending_dropped < 0xffffU) {
                sub->u.queue.pending_dropped++;
            }
            return;
        }
        slot = sub_slot(sub, sub->u.queue.head);
        if (slot->topic) {
            if (*overwritten_cnt < overwritten_cap) {
                overwritten[(*overwritten_cnt)++] = slot->topic;
            }
            slot->topic = MR_NULL;
        }
        slot->len = 0U;
        sub->u.queue.head
            = (mr_uint16_t)((sub->u.queue.head + 1U) % sub->u.queue.depth);
        sub->u.queue.count--;
        if (sub->u.queue.pending_dropped < 0xffffU) {
            sub->u.queue.pending_dropped++;
        }
    }

    /* Copy payload and metadata into tail slot */
    slot = sub_slot(sub, sub->u.queue.tail);
    slot_dst = sub_slot_data(sub, sub->u.queue.tail);
    slot->flags = 0U;
    store_len = len;
    if ((sub->u.queue.msg_size > 0U) && (store_len > sub->u.queue.msg_size)) {
        store_len = sub->u.queue.msg_size;
        slot->flags |= MR_XBUS_FLAG_TRUNCATED;
    }
    if (store_len > 0U) {
        mr_memcpy(slot_dst, data, store_len);
    }
    slot->len = store_len;
    slot->topic = mr_xbus_topic_get(topic);
    slot->seq = topic->seq;
    slot->stamp = topic->stamp;
    slot->owner = topic->owner;

    /* Advance ring tail and notify subscriber */
    sub->u.queue.tail
        = (mr_uint16_t)((sub->u.queue.tail + 1U) % sub->u.queue.depth);
    sub->u.queue.count++;
    xbus_notify_list_push(nlist, sub);
}

static mr_err_t sub_init(mr_xbus_sub_t *sub, const mr_clazz_t *clazz,
                         const char *pattern,
                         const mr_xbus_sub_config_t *config) {
    mr_uint16_t q_depth, q_msg_size;
    mr_xbus_topic_t *existing;
    mr_xbus_domain_t *domain;
    mr_xbus_notify_t *notify;
    mr_uint8_t mode, flags;
    mr_bool_t is_wildcard;
    void *slots, *param;
    mr_uint32_t hash;
    mr_err_t ret;
    int mask;

    /* Get current domain */
    domain = mr_xbus_domain_current();
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Load subscription configuration */
    flags = MR_XBUS_SUB_RETAIN;
    mode = MR_XBUS_SUB_STATE;
    notify = MR_NULL;
    param = MR_NULL;
    slots = MR_NULL;
    q_msg_size = 0U;
    q_depth = 0U;
    if (config) {
        flags = (mr_uint8_t)(config->flags & XBUS_SUB_F_PUBLIC_MASK);
        q_depth = config->queue_depth;
        q_msg_size = config->msg_size;
        notify = config->notify;
        param = config->param;
        mode = config->mode;
    }

    /* Validate subscription mode and queue depth */
    if ((mode != MR_XBUS_SUB_STATE) && (mode != MR_XBUS_SUB_QUEUE)) {
        return -MR_EINVAL;
    }
    if ((mode == MR_XBUS_SUB_QUEUE) && (q_depth == 0U)) {
        return -MR_EINVAL;
    }

    /* Pre-allocate queue slot pool outside lock */
    if (mode == MR_XBUS_SUB_QUEUE) {
        slots = sub_slots_alloc(q_depth, q_msg_size);
        if (!slots) {
            return -MR_ENOMEM;
        }
    }

    /* Init subscription storage */
    ret = xbus_path_resolve(domain, pattern, MR_TRUE, &sub->pattern,
                            &sub->pattern_len, &hash, XBUS_INAME_PTR(sub),
                            XBUS_INAME_CAP(sub), &is_wildcard);
    if (ret != 0) {
        sub_slots_free(slots, q_depth, q_msg_size);
        return ret;
    }
    mr_list_init(&sub->bus_node);
    mr_list_init(&sub->domain_node);
    mr_list_init(&sub->binds);
    sub->flags = flags;
    if (is_wildcard) {
        sub->flags |= XBUS_SUB_F_WILDCARD;
    }
    if (mode == MR_XBUS_SUB_QUEUE) {
        sub->flags |= XBUS_SUB_F_QUEUE;
        sub->u.queue.slots = slots;
        sub->u.queue.depth = q_depth;
        sub->u.queue.head = 0U;
        sub->u.queue.tail = 0U;
        sub->u.queue.count = 0U;
        sub->u.queue.msg_size = q_msg_size;
        sub->u.queue.pending_dropped = 0U;
    } else {
        mr_list_init(&sub->u.state.dirty_list);
        sub->u.state.dirty_count = 0U;
    }
    sub->notify = notify;
    sub->param = param;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Ensure owning domain is still registered */
    if ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U) {
        ret = -MR_ENOENT;
        goto _err_free;
    }

    /* Reject exact subscription if ACL forbids */
    if (!is_wildcard) {
        existing = topic_find(sub->pattern, sub->pattern_len, hash);
        if (existing && ((existing->flags & XBUS_TOPIC_F_REGISTERED) != 0U)
            && ((existing->read_mask & MR_XBUS_ACL_DOMAIN(domain)) == 0U)) {
            ret = -MR_EPERM;
            goto _err_free;
        }
    }

    /* Get domain reference for subscription */
    if (!mr_xbus_domain_get(domain)) {
        ret = -MR_ENOENT;
        goto _err_free;
    }

    /* Init object */
    ret = mr_object_init((mr_object_t *)sub, clazz);
    if (ret != 0) {
        goto _err_put;
    }

    /* Register subscription */
    sub->domain = domain;
    sub->flags |= XBUS_SUB_F_REGISTERED;
    mr_list_add(&__xbus_sub_list, &sub->bus_node);
    mr_list_add(&domain->subs, &sub->domain_node);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return 0;
_err_put:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Put domain reference */
    mr_xbus_domain_put(domain);
    goto _err_cleanup;
_err_free:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
_err_cleanup:
    /* Free subscription resources */
    sub_slots_free(slots, q_depth, q_msg_size);
    xbus_str_free(&sub->pattern, &sub->pattern_len, XBUS_INAME_PTR(sub));
    return ret;
}

static mr_err_t sub_sync_and_check(mr_xbus_sub_t *sub) {
    mr_bool_t active;
    mr_err_t ret;
    int mask;

    /* Hold reference across retain notifications */
    if (!mr_xbus_sub_get(sub)) {
        return -MR_ENOENT;
    }

    /* Bind topics and flush retain notifications */
    ret = sub_sync_topics(sub);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Check whether subscription remains active */
    active = sub_is_active(sub);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Unregister if sync failed or inactive */
    if ((ret != 0) || (!active)) {
        mr_xbus_sub_del(sub);
    }

    /* Put reference; may free dynamic subscription */
    mr_xbus_sub_put(sub);
    if (ret != 0) {
        return ret;
    }
    return active ? 0 : -MR_ENOENT;
}

static mr_ssize_t sub_pull_state(mr_xbus_sub_t *sub, void *buf, mr_size_t size,
                                 mr_xbus_meta_t *meta, mr_bool_t is_peek) {
    mr_xbus_topic_t *topic;
    mr_size_t copy_len;
    xbus_bind_t *bind;
    mr_uint8_t flags;

    /* Check for pending dirty binding */
    if (!mr_list_is_empty(&sub->u.state.dirty_list)) {
        bind = MR_LIST_ENTRY(sub->u.state.dirty_list.next, xbus_bind_t,
                             dirty_node);
        topic = bind->topic;
    } else {
        return -MR_EAGAIN;
    }

    /* Copy latest topic snapshot and metadata */
    copy_len = MR_MIN(size, (mr_size_t)topic->buf.len);
    if (copy_len > 0U) {
        mr_memcpy(buf, topic->buf.data, copy_len);
    }
    if ((topic->flags & XBUS_TOPIC_F_STALE) != 0U) {
        flags = MR_XBUS_FLAG_STALE;
    } else {
        flags = 0U;
    }
    if (size < (mr_size_t)topic->buf.len) {
        flags |= MR_XBUS_FLAG_TRUNCATED;
    }
    if (bind->dropped > 0U) {
        flags |= MR_XBUS_FLAG_DROPPED;
    }
    if (meta) {
        meta->topic = topic;
        meta->seq = topic->seq;
        meta->stamp = topic->stamp;
        meta->len = topic->buf.len;
        meta->dropped = bind->dropped;
        meta->type_id = topic->type_id;
        meta->owner = topic->owner;
        meta->flags = flags;
    }

    /* Consume dirty state when reading */
    if (!is_peek) {
        bind->last_seq = topic->seq;
        bind->dropped = 0U;
        bind->flags &= (mr_uint8_t)(~XBUS_BIND_F_DIRTY);
        mr_list_del(&bind->dirty_node);
        if (sub->u.state.dirty_count > 0U) {
            sub->u.state.dirty_count--;
        }
    }
    return (mr_ssize_t)copy_len;
}

static mr_ssize_t sub_pull_queue(mr_xbus_sub_t *sub, void *buf, mr_size_t size,
                                 mr_xbus_meta_t *meta, mr_bool_t is_peek,
                                 mr_xbus_topic_t **put_topic) {
    mr_uint8_t *slot_src;
    mr_size_t copy_len;
    xbus_slot_t *slot;
    mr_uint8_t flags;

    /* Check for pending queued slot */
    if (sub->u.queue.count != 0U) {
        slot_src = sub_slot_data(sub, sub->u.queue.head);
        slot = sub_slot(sub, sub->u.queue.head);
    } else {
        return -MR_EAGAIN;
    }

    /* Copy queued payload and metadata */
    copy_len = MR_MIN(size, (mr_size_t)slot->len);
    if (copy_len > 0U) {
        mr_memcpy(buf, slot_src, copy_len);
    }
    flags = slot->flags;
    if (size < (mr_size_t)slot->len) {
        flags |= MR_XBUS_FLAG_TRUNCATED;
    }
    if (sub->u.queue.pending_dropped > 0U) {
        flags |= MR_XBUS_FLAG_DROPPED;
    }
    if (meta) {
        /* Hide topics unregistered since enqueue */
        if (slot->topic
            && ((slot->topic->flags & XBUS_TOPIC_F_REGISTERED) != 0U)) {
            meta->topic = slot->topic;
        } else {
            meta->topic = MR_NULL;
        }
        meta->seq = slot->seq;
        meta->stamp = slot->stamp;
        meta->len = slot->len;
        meta->dropped = sub->u.queue.pending_dropped;
        meta->type_id = slot->topic ? slot->topic->type_id : 0U;
        meta->owner = slot->owner;
        meta->flags = flags;
    }

    /* Pop head slot when reading */
    if (!is_peek) {
        *put_topic = slot->topic;
        slot->topic = MR_NULL;
        slot->len = 0U;
        sub->u.queue.pending_dropped = 0U;
        sub->u.queue.head
            = (mr_uint16_t)((sub->u.queue.head + 1U) % sub->u.queue.depth);
        sub->u.queue.count--;
    }
    return (mr_ssize_t)copy_len;
}

static mr_ssize_t sub_pull(mr_xbus_sub_t *sub, void *buf, mr_size_t size,
                           mr_xbus_meta_t *meta, mr_bool_t is_peek) {
    mr_xbus_topic_t *put_topic;
    mr_ssize_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((sub != MR_NULL) && MR_OBJECT_IS_INITED(sub));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(sub, xbus_sub));
    if ((size > 0U) && (!buf)) {
        return -MR_EINVAL;
    }

    /* Init deferred topic release */
    put_topic = MR_NULL;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Reject inactive subscription */
    if (!sub_is_active(sub)) {
        ret = -MR_ECANCELED;
        goto _exit;
    }

    /* Pull from STATE or QUEUE storage */
    if ((sub->flags & XBUS_SUB_F_QUEUE) != 0U) {
        ret = sub_pull_queue(sub, buf, size, meta, is_peek, &put_topic);
    } else {
        ret = sub_pull_state(sub, buf, size, meta, is_peek);
    }
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Release dequeued topic reference outside lock */
    if (put_topic) {
        mr_xbus_topic_put(put_topic);
    }

    /* Trace subscription read */
    if ((!is_peek) && (ret >= 0)) {
        MR_TRACE_EVENT("read", sub->domain->id, sub, (mr_size_t)ret);
    }
    return ret;
}

mr_xbus_domain_t *mr_xbus_domain_default(void) {
    return &__xbus_host_domain;
}

#if !defined(MR_USE_MODULE_XBUS_MULTIUSER)
mr_xbus_domain_t *mr_xbus_domain_current(void) {
    mr_xbus_domain_t *domain;
    int mask;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Get current domain */
    if (__xbus_current_domain) {
        domain = __xbus_current_domain;
    } else {
        domain = &__xbus_host_domain;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return domain;
}

mr_xbus_domain_t *mr_xbus_domain_switch(mr_xbus_domain_t *domain) {
    mr_xbus_domain_t *previous;
    int mask;

    /* Check parameter */
    MR_ASSERT((domain != MR_NULL) && MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Switch current domain */
    if (__xbus_current_domain) {
        previous = __xbus_current_domain;
    } else {
        previous = &__xbus_host_domain;
    }
    __xbus_current_domain = domain;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return previous;
}
#endif /* !defined(MR_USE_MODULE_XBUS_MULTIUSER) */

mr_err_t mr_xbus_domain_init(mr_xbus_domain_t *domain, const char *name) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xbus_domain);

    /* Check parameter */
    MR_ASSERT(domain != MR_NULL);
    MR_ASSERT(name != MR_NULL);

    /* Init domain */
    return domain_init(domain, clazz, name);
}

mr_xbus_domain_t *mr_xbus_domain_create(const char *name) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xbus_domain);
    mr_xbus_domain_t *domain;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(name != MR_NULL);

    /* Create domain */
    domain = mr_malloc(sizeof(mr_xbus_domain_t));
    if (!domain) {
        return MR_NULL;
    }

    /* Init domain */
    ret = domain_init(domain, clazz, name);
    if (ret != 0) {
        mr_free(domain);
        return MR_NULL;
    }
    return domain;
}

mr_err_t mr_xbus_domain_del(mr_xbus_domain_t *domain) {
    mr_xbus_topic_t *topic;
    mr_xbus_acl_t bit;
    mr_list_t *pos;
    mr_uint32_t b;
    int mask;

    /* Check parameter */
    MR_ASSERT((domain != MR_NULL) && MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Built-in host domain cannot be deleted */
    if (domain == &__xbus_host_domain) {
        return -MR_EPERM;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Unregister first and keep ID bit during reset */
    if ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        return -MR_ENOENT;
    }
    domain->flags &= (mr_uint8_t)(~XBUS_DOMAIN_F_REGISTERED);
    domain->flags |= XBUS_DOMAIN_F_CLOSING;
    mr_list_del(&domain->node);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Reset subscriptions and mark topics stale */
    domain_reset(domain, MR_TRUE);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Scrub ACL bits and release domain ID */
    bit = MR_XBUS_ACL_DOMAIN(domain);
    for (b = 0U; b < MR_CFG_XBUS_TOPIC_BUCKETS; b++) {
        MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
            topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
            /* Keep ACL_ALL topics public */
            if (topic->read_mask != MR_XBUS_ACL_ALL) {
                topic->read_mask &= (mr_xbus_acl_t)(~bit);
            }
            if (topic->write_mask != MR_XBUS_ACL_ALL) {
                topic->write_mask &= (mr_xbus_acl_t)(~bit);
            }
        }
    }
    domain->flags &= (mr_uint8_t)(~XBUS_DOMAIN_F_CLOSING);
    __xbus_domain_bitmap &= (mr_xbus_acl_t)(~bit);

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Delete object */
    mr_object_del((mr_object_t *)domain);
    return 0;
}

mr_err_t mr_xbus_domain_reset(mr_xbus_domain_t *domain) {
    /* Resolve domain */
    domain = domain_resolve(domain);
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Reset active domain */
    return domain_reset(domain, MR_FALSE);
}

mr_xbus_domain_t *mr_xbus_domain_find(const char *name) {
    mr_xbus_domain_t *dom;
    mr_size_t len;
    int mask;

    /* Check parameter */
    if (!domain_name_valid(name, &len)) {
        return MR_NULL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Find domain and acquire reference */
    dom = domain_find(name, (mr_uint16_t)len);
    if (dom) {
        dom = mr_xbus_domain_get(dom);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return dom;
}

mr_err_t mr_xbus_topic_del(mr_xbus_topic_t *topic) {
    mr_list_t *pos, *next;
    mr_list_t free_list;
    xbus_bind_t *bind;
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));

    /* Init free binding list */
    mr_list_init(&free_list);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Unregister topic from bucket */
    if ((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        return -MR_ENOENT;
    }
    topic->flags &= (mr_uint8_t)(~XBUS_TOPIC_F_REGISTERED);
    mr_list_del(&topic->hash_node);

    /* Detach all subscriber bindings */
    MR_LIST_FOR_EACH_SAFE(pos, next, &topic->binds) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, topic_node);
        bind_detach(bind, &free_list);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Free bindings outside lock */
    bind_list_free(&free_list);

    /* Delete object */
    mr_object_del((mr_object_t *)topic);
    return 0;
}

mr_err_t mr_xbus_topic_init(mr_xbus_topic_t *topic, const char *path,
                            const mr_xbus_topic_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xbus_topic);
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(topic != MR_NULL);
    MR_ASSERT(path != MR_NULL);

    /* Init topic */
    ret = topic_init(topic, clazz, path, config);
    if (ret != 0) {
        return ret;
    }

    /* Bind matching subscriptions */
    ret = topic_sync_subs(topic);
    if (ret != 0) {
        mr_xbus_topic_del(topic);
        return ret;
    }
    return 0;
}

mr_xbus_topic_t *mr_xbus_topic_create(const char *path,
                                      const mr_xbus_topic_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xbus_topic);
    mr_xbus_topic_t *topic;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(path != MR_NULL);

    /* Create topic */
    topic = mr_malloc(sizeof(mr_xbus_topic_t));
    if (!topic) {
        return MR_NULL;
    }

    /* Init topic */
    ret = topic_init(topic, clazz, path, config);
    if (ret != 0) {
        mr_free(topic);
        return MR_NULL;
    }

    /* Bind matching subscriptions */
    ret = topic_sync_subs(topic);
    if (ret != 0) {
        /* Dynamic release in delete frees the topic */
        mr_xbus_topic_del(topic);
        return MR_NULL;
    }
    return topic;
}

mr_xbus_topic_t *mr_xbus_topic_find(const char *path) {
    char scratch[XBUS_FIND_SCRATCH_LEN];
    mr_xbus_domain_t *domain;
    mr_xbus_name_t resolved;
    mr_xbus_topic_t *topic;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    if (!path) {
        return MR_NULL;
    }

    /* Get current domain */
    domain = mr_xbus_domain_current();
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Resolve relative or absolute path */
    ret = xbus_path_resolve(domain, path, MR_FALSE, &resolved.str,
                            &resolved.len, &resolved.hash, scratch,
                            sizeof(scratch), MR_NULL);
    if (ret != 0) {
        return MR_NULL;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Find topic and acquire reference */
    topic = topic_find(resolved.str, resolved.len, resolved.hash);
    if (topic) {
        topic = mr_xbus_topic_get(topic);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Free temporary resolved path */
    xbus_str_free(&resolved.str, &resolved.len, scratch);
    return topic;
}

mr_err_t mr_xbus_topic_acl_set(mr_xbus_topic_t *topic, mr_xbus_acl_t read_mask,
                               mr_xbus_acl_t write_mask) {
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Update ACL masks */
    topic->read_mask = read_mask;
    topic->write_mask = write_mask;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Re-sync bindings against updated ACL */
    return topic_sync_subs(topic);
}

mr_err_t mr_xbus_topic_acl_grant(mr_xbus_topic_t *topic,
                                 mr_xbus_domain_t *domain, mr_bool_t read,
                                 mr_bool_t write) {
    mr_xbus_acl_t bit;
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));

    /* Resolve domain */
    domain = domain_resolve(domain);
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Validate topic and domain registration */
    if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
        || ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        return -MR_ENOENT;
    }

    /* Grant requested ACL bits */
    bit = MR_XBUS_ACL_DOMAIN(domain);
    if (read) {
        topic->read_mask |= bit;
    }
    if (write) {
        topic->write_mask |= bit;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Re-sync bindings if read permission changed */
    return read ? topic_sync_subs(topic) : 0;
}

mr_err_t mr_xbus_topic_acl_revoke(mr_xbus_topic_t *topic,
                                  mr_xbus_domain_t *domain, mr_bool_t read,
                                  mr_bool_t write) {
    mr_xbus_acl_t bit;
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));

    /* Resolve domain */
    domain = domain_resolve(domain);
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Validate topic and domain registration */
    if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
        || ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U)) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        return -MR_ENOENT;
    }

    /* Revoke requested ACL bits */
    bit = MR_XBUS_ACL_DOMAIN(domain);
    if (read) {
        topic->read_mask &= (mr_xbus_acl_t)(~bit);
    }
    if (write) {
        topic->write_mask &= (mr_xbus_acl_t)(~bit);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Re-sync bindings if read permission changed */
    return read ? topic_sync_subs(topic) : 0;
}

mr_err_t mr_xbus_publish(mr_xbus_topic_t *topic, const void *data,
                         mr_size_t len) {
    mr_xbus_topic_t *overwritten_stack[XBUS_TOPIC_REF_STACK_CAP];
    mr_size_t overwritten_cap, overwritten_cnt, need_cap;
    mr_xbus_topic_t **overwritten;
    mr_xbus_sub_t *grow_sub, *sub;
    mr_uint8_t *old_buf, *new_buf;
    mr_uint16_t len16, grow_idx;
    mr_xbus_domain_t *domain;
    xbus_notify_list_t nlist;
    mr_size_t copy_len;
    xbus_vbuf_t *vbuf;
    xbus_bind_t *bind;
    xbus_slot_t *slot;
    mr_list_t *pos;
    mr_tick_t now;
    mr_err_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));
    if ((len > 0xffffU) || ((len > 0U) && (!data))) {
        return -MR_EINVAL;
    }

    /* Get current domain */
    domain = mr_xbus_domain_current();
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Validate payload size */
    len16 = (mr_uint16_t)len;
    if (((topic->flags & XBUS_TOPIC_F_FIXED) != 0U)
        && (len16 != topic->max_size)) {
        return -MR_EINVAL;
    }
    if ((topic->max_size > 0U) && (len16 > topic->max_size)) {
        return -MR_EINVAL;
    }

    /* Init publish collectors */
    overwritten_cap = XBUS_TOPIC_REF_STACK_CAP;
    overwritten = overwritten_stack;
    xbus_notify_list_init(&nlist);
    overwritten_cnt = 0U;
    old_buf = MR_NULL;
    new_buf = MR_NULL;
    grow_idx = 0U;

    while (1) {
        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);

        /* Check topic and domain registration */
        if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
            || ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U)) {
            ret = -MR_ENOENT;
            goto _err_unlock;
        }

        /* Enforce write ACL */
        if ((topic->write_mask & MR_XBUS_ACL_DOMAIN(domain)) == 0U) {
            ret = -MR_EPERM;
            goto _err_unlock;
        }

        /* Ensure collectors fit all bound subscribers */
        need_cap = 0U;
        MR_LIST_FOR_EACH(pos, &topic->binds) {
            need_cap++;
        }
        if (need_cap > nlist.cap) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

            /* Reserve notification list capacity */
            ret = xbus_notify_list_reserve(&nlist, need_cap);
            if (ret != 0) {
                goto _err_free;
            }

            /* Grow overwritten reference collector too */
            if (need_cap > overwritten_cap) {
                if (overwritten != overwritten_stack) {
                    mr_free(overwritten);
                    overwritten = overwritten_stack;
                    overwritten_cap = XBUS_TOPIC_REF_STACK_CAP;
                }
                overwritten = mr_malloc(need_cap * sizeof(mr_xbus_topic_t *));
                if (!overwritten) {
                    overwritten = overwritten_stack;
                    ret = -MR_ENOMEM;
                    goto _err_free;
                }
                overwritten_cap = need_cap;
            }
            continue;
        }

        /* Grow topic buffer if payload exceeds capacity */
        if (topic->buf.cap < len16) {
            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

            /* Allocate new topic buffer */
            new_buf = mr_malloc(len16);
            if (!new_buf) {
                ret = -MR_ENOMEM;
                goto _err_free;
            }

            /* Lock */
            mask = mr_spinlock_lock_irqsave(&__xbus_lock);

            /* Install topic buffer */
            xbus_buf_install(&topic->buf, new_buf, len16, &old_buf);

            /* Unlock */
            mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

            /* Free replaced topic buffer */
            if (old_buf) {
                mr_free(old_buf);
                old_buf = MR_NULL;
            }
            continue;
        }

        /* Grow QUEUE tail slot outside lock if needed */
        if (len16 > 0U) {
            grow_sub = sub_queue_grow_find(topic, len16, &grow_idx);
            if (grow_sub != MR_NULL) {
                /* Unlock */
                mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

                /* Allocate larger subscriber slot buffer */
                new_buf = mr_malloc(len16);
                if (!new_buf) {
                    mr_xbus_sub_put(grow_sub);
                    ret = -MR_ENOMEM;
                    goto _err_free;
                }

                /* Lock */
                mask = mr_spinlock_lock_irqsave(&__xbus_lock);

                /* Install larger tail slot buffer under lock */
                vbuf = sub_vbuf(grow_sub, grow_idx);
                if (len16 > vbuf->cap) {
                    slot = sub_slot(grow_sub, grow_idx);
                    if (slot->topic && (slot->len > 0U) && vbuf->data) {
                        copy_len = MR_MIN(slot->len, vbuf->cap);
                        mr_memcpy(new_buf, vbuf->data, copy_len);
                    }
                    old_buf = vbuf->data;
                    vbuf->data = new_buf;
                    vbuf->cap = len16;
                } else {
                    old_buf = new_buf;
                }

                /* Unlock */
                mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

                /* Free replaced slot buffer */
                if (old_buf) {
                    mr_free(old_buf);
                    old_buf = MR_NULL;
                }
                mr_xbus_sub_put(grow_sub);
                continue;
            }
        }

        /* Commit payload and metadata under lock */
        now = mr_clock_tick();
        if (len16 > 0U) {
            mr_memcpy(topic->buf.data, data, len16);
        }
        topic->buf.len = len16;
        topic->seq++;

        /* Skip zero, reserved for never published */
        if (topic->seq == 0U) {
            topic->seq = 1U;
        }
        topic->stamp = now;
        topic->owner = domain->id;
        topic->flags &= (mr_uint8_t)(~XBUS_TOPIC_F_STALE);

        /* Deliver message to bound subscribers */
        MR_LIST_FOR_EACH(pos, &topic->binds) {
            bind = MR_LIST_ENTRY(pos, xbus_bind_t, topic_node);
            sub = bind->sub;
            if (!sub_is_active(sub)) {
                continue;
            }
            if ((topic->read_mask & MR_XBUS_ACL_DOMAIN(sub->domain)) == 0U) {
                continue;
            }

            if ((sub->flags & XBUS_SUB_F_QUEUE) == 0U) {
                /* STATE: coalesce onto dirty list */
                if ((bind->flags & XBUS_BIND_F_DIRTY) == 0U) {
                    bind->flags |= XBUS_BIND_F_DIRTY;
                    mr_list_add(&sub->u.state.dirty_list, &bind->dirty_node);
                    sub->u.state.dirty_count++;
                } else if (bind->dropped < 0xffffU) {
                    bind->dropped++;
                }
                xbus_notify_list_push(&nlist, sub);
            } else if (sub->u.queue.slots) {
                /* QUEUE: enqueue into subscriber ring buffer */
                sub_queue_enqueue(sub, topic, data, len16, overwritten,
                                  overwritten_cap, &overwritten_cnt, &nlist);
            }
        }

        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        break;
    }

    /* Release overwritten topic references outside lock */
    while (overwritten_cnt > 0U) {
        mr_xbus_topic_put(overwritten[--overwritten_cnt]);
    }
    if (overwritten != overwritten_stack) {
        mr_free(overwritten);
    }

    /* Trace topic publish */
    MR_TRACE_EVENT("publish", domain->id, topic, len);

    /* Flush notifications outside lock */
    xbus_notify_list_flush(&nlist);
    return 0;
_err_unlock:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
_err_free:
    /* Free temporary collectors */
    xbus_notify_list_free(&nlist);
    if (overwritten != overwritten_stack) {
        mr_free(overwritten);
    }
    return ret;
}

mr_err_t mr_xbus_publish_path(const char *path, const void *data,
                              mr_size_t len) {
    mr_xbus_topic_t *topic;
    mr_err_t ret;

    /* Find topic by path */
    topic = mr_xbus_topic_find(path);
    if (!topic) {
        return -MR_ENOENT;
    }

    /* Publish message and release topic reference */
    ret = mr_xbus_publish(topic, data, len);
    mr_xbus_topic_put(topic);
    return ret;
}

mr_ssize_t mr_xbus_topic_read(mr_xbus_topic_t *topic, void *buf, mr_size_t size,
                              mr_xbus_meta_t *meta) {
    mr_xbus_domain_t *domain;
    mr_size_t copy_len;
    mr_uint8_t flags;
    mr_ssize_t ret;
    int mask;

    /* Check parameter */
    MR_ASSERT((topic != MR_NULL) && MR_OBJECT_IS_INITED(topic));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(topic, xbus_topic));
    if ((size > 0U) && (!buf)) {
        return -MR_EINVAL;
    }

    /* Get current domain */
    domain = mr_xbus_domain_current();
    MR_ASSERT(MR_OBJECT_IS_INITED(domain));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(domain, xbus_domain));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Validate registration, ACL and published state */
    if (((topic->flags & XBUS_TOPIC_F_REGISTERED) == 0U)
        || ((domain->flags & XBUS_DOMAIN_F_REGISTERED) == 0U)) {
        ret = -MR_ENOENT;
        goto _exit;
    }
    if ((topic->read_mask & MR_XBUS_ACL_DOMAIN(domain)) == 0U) {
        ret = -MR_EPERM;
        goto _exit;
    }
    if (topic->seq == 0U) {
        ret = -MR_EAGAIN;
        goto _exit;
    }

    /* Copy latest snapshot and metadata */
    copy_len = MR_MIN(size, (mr_size_t)topic->buf.len);
    if (copy_len > 0U) {
        mr_memcpy(buf, topic->buf.data, copy_len);
    }
    if ((topic->flags & XBUS_TOPIC_F_STALE) != 0U) {
        flags = MR_XBUS_FLAG_STALE;
    } else {
        flags = 0U;
    }
    if (size < (mr_size_t)topic->buf.len) {
        flags |= MR_XBUS_FLAG_TRUNCATED;
    }
    if (meta) {
        meta->topic = topic;
        meta->seq = topic->seq;
        meta->stamp = topic->stamp;
        meta->len = topic->buf.len;
        meta->dropped = 0U;
        meta->type_id = topic->type_id;
        meta->owner = topic->owner;
        meta->flags = flags;
    }
    ret = (mr_ssize_t)copy_len;
_exit:
    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return ret;
}

mr_ssize_t mr_xbus_topic_read_path(const char *path, void *buf, mr_size_t size,
                                   mr_xbus_meta_t *meta) {
    mr_xbus_topic_t *topic;
    mr_ssize_t ret;

    /* Find topic by path */
    topic = mr_xbus_topic_find(path);
    if (!topic) {
        return -MR_ENOENT;
    }

    /* Read latest snapshot and release topic reference */
    ret = mr_xbus_topic_read(topic, buf, size, meta);
    mr_xbus_topic_put(topic);
    return ret;
}

mr_err_t mr_xbus_topic_foreach(mr_xbus_topic_iter_t *iter, void *param) {
    mr_xbus_topic_t *stack_buf[XBUS_TOPIC_REF_STACK_CAP];
    mr_xbus_topic_t **topics;
    mr_size_t count, cap, i;
    mr_xbus_topic_t *topic;
    mr_list_t *pos;
    mr_uint32_t b;
    int ret, mask;

    /* Check parameter */
    MR_ASSERT(iter != MR_NULL);

    /* Init topic collector */
    cap = XBUS_TOPIC_REF_STACK_CAP;
    topics = stack_buf;
    count = 0U;
    ret = 0;

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Count registered topics across topic buckets */
    for (b = 0U; b < MR_CFG_XBUS_TOPIC_BUCKETS; b++) {
        MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
            count++;
        }
    }
    if (count > cap) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

        /* Grow topic reference array outside lock */
        topics = mr_malloc(count * sizeof(mr_xbus_topic_t *));
        if (!topics) {
            return -MR_ENOMEM;
        } else {
            cap = count;
        }

        /* Lock */
        mask = mr_spinlock_lock_irqsave(&__xbus_lock);
    }

    /* Acquire topic references under lock */
    for (count = 0U, b = 0U; (b < MR_CFG_XBUS_TOPIC_BUCKETS) && (count < cap);
         b++) {
        MR_LIST_FOR_EACH(pos, &__xbus_topic_buckets[b]) {
            if (count >= cap) {
                break;
            }
            topic = MR_LIST_ENTRY(pos, mr_xbus_topic_t, hash_node);
            if (((topic->flags & XBUS_TOPIC_F_REGISTERED) != 0U)
                && mr_xbus_topic_get(topic)) {
                topics[count++] = topic;
            }
        }
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Call iterator and put topic references */
    for (i = 0U; i < count; i++) {
        if (ret == 0) {
            ret = iter(topics[i], param);
        }
        mr_xbus_topic_put(topics[i]);
    }

    /* Free temporary topic array */
    if (topics != stack_buf) {
        mr_free(topics);
    }
    return ret;
}

mr_err_t mr_xbus_sub_del(mr_xbus_sub_t *sub) {
    mr_list_t *pos, *next;
    mr_list_t free_list;
    xbus_bind_t *bind;
    int mask;

    /* Check parameter */
    MR_ASSERT((sub != MR_NULL) && MR_OBJECT_IS_INITED(sub));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(sub, xbus_sub));

    /* Init free binding list */
    mr_list_init(&free_list);

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Unregister subscription */
    if ((sub->flags & XBUS_SUB_F_REGISTERED) == 0U) {
        /* Unlock */
        mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
        return -MR_ENOENT;
    }
    sub->flags &= (mr_uint8_t)(~XBUS_SUB_F_REGISTERED);
    sub->flags |= XBUS_SUB_F_DETACHED;
    mr_list_del(&sub->domain_node);
    mr_list_del(&sub->bus_node);

    /* Detach all bindings */
    MR_LIST_FOR_EACH_SAFE(pos, next, &sub->binds) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, sub_node);
        bind_detach(bind, &free_list);
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);

    /* Free bindings and drain queue outside lock */
    bind_list_free(&free_list);
    sub_queue_clear(sub);

    /* Delete object */
    mr_object_del((mr_object_t *)sub);
    return 0;
}

mr_err_t mr_xbus_sub_init(mr_xbus_sub_t *sub, const char *pattern,
                          const mr_xbus_sub_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_STATIK(xbus_sub);
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(sub != MR_NULL);
    MR_ASSERT(pattern != MR_NULL);

    /* Init subscription */
    ret = sub_init(sub, clazz, pattern, config);
    if (ret != 0) {
        return ret;
    }

    /* Bind matching topics */
    return sub_sync_and_check(sub);
}

mr_xbus_sub_t *mr_xbus_sub_create(const char *pattern,
                                  const mr_xbus_sub_config_t *config) {
    const mr_clazz_t *clazz = MR_CLAZZES_DYNAMIC(xbus_sub);
    mr_xbus_sub_t *sub;
    mr_err_t ret;

    /* Check parameter */
    MR_ASSERT(pattern != MR_NULL);

    /* Create subscription */
    sub = mr_malloc(sizeof(mr_xbus_sub_t));
    if (!sub) {
        return MR_NULL;
    }

    /* Init subscription */
    ret = sub_init(sub, clazz, pattern, config);
    if (ret != 0) {
        mr_free(sub);
        return MR_NULL;
    }

    /* Bind matching topics */
    ret = sub_sync_and_check(sub);
    if (ret != 0) {
        return MR_NULL;
    }
    return sub;
}

mr_ssize_t mr_xbus_sub_read(mr_xbus_sub_t *sub, void *buf, mr_size_t size,
                            mr_xbus_meta_t *meta) {
    /* Read next unread message */
    return sub_pull(sub, buf, size, meta, MR_FALSE);
}

mr_ssize_t mr_xbus_sub_peek(mr_xbus_sub_t *sub, void *buf, mr_size_t size,
                            mr_xbus_meta_t *meta) {
    /* Peek next unread message */
    return sub_pull(sub, buf, size, meta, MR_TRUE);
}

mr_uint32_t mr_xbus_sub_pending(mr_xbus_sub_t *sub) {
    mr_uint32_t pending;
    int mask;

    /* Check parameter */
    MR_ASSERT((sub != MR_NULL) && MR_OBJECT_IS_INITED(sub));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(sub, xbus_sub));

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Read pending item count */
    if ((sub->flags & XBUS_SUB_F_QUEUE) == 0U) {
        pending = sub->u.state.dirty_count;
    } else {
        pending = sub->u.queue.count;
    }

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return pending;
}

mr_err_t mr_xbus_sub_clear(mr_xbus_sub_t *sub) {
    mr_list_t *pos, *next;
    xbus_bind_t *bind;
    int mask;

    /* Check parameter */
    MR_ASSERT((sub != MR_NULL) && MR_OBJECT_IS_INITED(sub));
    MR_ASSERT(MR_OBJECT_IS_CLAZZES(sub, xbus_sub));

    /* Clear QUEUE slots outside lock */
    if ((sub->flags & XBUS_SUB_F_QUEUE) != 0U) {
        sub_queue_clear(sub);
        return 0;
    }

    /* Lock */
    mask = mr_spinlock_lock_irqsave(&__xbus_lock);

    /* Clear STATE dirty list */
    MR_LIST_FOR_EACH_SAFE(pos, next, &sub->u.state.dirty_list) {
        bind = MR_LIST_ENTRY(pos, xbus_bind_t, dirty_node);
        bind->flags &= (mr_uint8_t)(~XBUS_BIND_F_DIRTY);
        mr_list_del(&bind->dirty_node);
        bind->dropped = 0U;
    }
    sub->u.state.dirty_count = 0U;

    /* Unlock */
    mr_spinlock_unlock_irqrestore(&__xbus_lock, mask);
    return 0;
}

static mr_xbus_domain_t *domain_obj_release(mr_object_t *obj) {
    mr_xbus_domain_t *domain;

    /* Get domain */
    domain = MR_CONTAINER_OF(obj, mr_xbus_domain_t, parent);

    /* Free domain name */
    xbus_str_free(&domain->name, &domain->name_len, XBUS_INAME_PTR(domain));
    return domain;
}

static void domain_statik_release(mr_object_t *obj) {
    /* Release domain */
    domain_obj_release(obj);
}

static void domain_dynamic_release(mr_object_t *obj) {
    mr_xbus_domain_t *domain;

    /* Release domain */
    domain = domain_obj_release(obj);

    /* Free domain */
    mr_free(domain);
}

static mr_xbus_topic_t *topic_obj_release(mr_object_t *obj) {
    mr_xbus_topic_t *topic;

    /* Get topic */
    topic = MR_CONTAINER_OF(obj, mr_xbus_topic_t, parent);

    /* Free topic buffer and name */
    xbus_buf_free(&topic->buf);
    xbus_str_free(&topic->name.str, &topic->name.len, XBUS_INAME_PTR(topic));
    return topic;
}

static void topic_statik_release(mr_object_t *obj) {
    /* Release topic */
    topic_obj_release(obj);
}

static void topic_dynamic_release(mr_object_t *obj) {
    mr_xbus_topic_t *topic;

    /* Release topic */
    topic = topic_obj_release(obj);

    /* Free topic */
    mr_free(topic);
}

static mr_xbus_sub_t *sub_obj_release(mr_object_t *obj) {
    mr_xbus_sub_t *sub;

    /* Get subscription */
    sub = MR_CONTAINER_OF(obj, mr_xbus_sub_t, parent);

    /* Free queue slot pool */
    if ((sub->flags & XBUS_SUB_F_QUEUE) != 0U) {
        sub_slots_free(sub->u.queue.slots, sub->u.queue.depth,
                       sub->u.queue.msg_size);
        sub->u.queue.slots = MR_NULL;
    }

    /* Free pattern string and release domain reference */
    xbus_str_free(&sub->pattern, &sub->pattern_len, XBUS_INAME_PTR(sub));
    if (sub->domain) {
        mr_xbus_domain_put(sub->domain);
        sub->domain = MR_NULL;
    }
    return sub;
}

static void sub_statik_release(mr_object_t *obj) {
    /* Release subscription */
    sub_obj_release(obj);
}

static void sub_dynamic_release(mr_object_t *obj) {
    mr_xbus_sub_t *sub;

    /* Release subscription */
    sub = sub_obj_release(obj);

    /* Free subscription */
    mr_free(sub);
}

static void mr_xbus_auto_init(void) {
    mr_uint32_t b;

    /* Init global topic buckets and registries */
    for (b = 0U; b < MR_CFG_XBUS_TOPIC_BUCKETS; b++) {
        mr_list_init(&__xbus_topic_buckets[b]);
    }
    mr_list_init(&__xbus_domain_list);
    mr_list_init(&__xbus_sub_list);
    __xbus_domain_bitmap = 0U;

    /* Init built-in host domain */
    __xbus_host_domain.name = XBUS_HOST_DOMAIN_NAME;
    __xbus_host_domain.name_len = sizeof(XBUS_HOST_DOMAIN_NAME) - 1U;
    mr_list_init(&__xbus_host_domain.node);
    mr_list_init(&__xbus_host_domain.subs);
    __xbus_host_domain.id = MR_XBUS_DOMAIN_HOST_ID;
    __xbus_host_domain.flags = XBUS_DOMAIN_F_REGISTERED;

    /* Init host domain object */
    mr_object_init((mr_object_t *)&__xbus_host_domain,
                   MR_CLAZZES_STATIK(xbus_domain));

    /* Register host domain */
    __xbus_domain_bitmap |= (mr_xbus_acl_t)(1U << MR_XBUS_DOMAIN_HOST_ID);
    mr_list_add(&__xbus_domain_list, &__xbus_host_domain.node);
}
MR_INIT_EXPORT(mr_xbus_auto_init, MR_INIT_LEVEL_MODULE);
#endif /* defined(MR_USE_MODULE_XBUS) */
