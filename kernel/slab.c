/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/kernel/mr_slab.h>
#include <mrX/libc/mr_string.h>

/* Slab map definition */
#define SLAB_MAP_NUM(_num)                                                     \
    (((_num) / MR_SLAB_MAP_BITS) + (((_num) % MR_SLAB_MAP_BITS) != 0U))

void *mr_slab_alloc(mr_slab_t *slab) {
    mr_uint32_t i, bit, off, valid;
    mr_atomic_t last, desired;
    mr_uint64_t mask;

    for (i = 0; i < SLAB_MAP_NUM(slab->num); i++) {
        /* Get valid bitmap */
        valid = MR_MIN(slab->num - (i * MR_SLAB_MAP_BITS), MR_SLAB_MAP_BITS);
        mask = valid == MR_SLAB_MAP_BITS ? MR_UINT64_MAX
                                         : ((1ULL << valid) - 1ULL);

        /* Get current bitmap */
        last = mr_atomic_load(&slab->map[i]);

        do {
            /* Get free bit */
            bit = (mr_uint32_t)mr_ffs64(~((mr_uint64_t)last) & mask);
            if (bit == 0) {
                /* No free bit */
                break;
            }

            /* Allocate bit */
            desired = last | (mr_atomic_t)(1ULL << (bit - 1U));
        } while (!mr_atomic_compare_exchange(&slab->map[i], &last, desired));

        /* Check allocation */
        if (bit == 0) {
            continue;
        }

        /* Get bit index */
        off = (i * MR_SLAB_MAP_BITS) + (bit - 1U);

        /* Return memory */
        return slab->buf + ((mr_uintptr_t)off * slab->size);
    }
    return MR_NULL;
}

static mr_uint32_t __mr_slab_ptr2index(mr_slab_t *slab, void *mem) {
    mr_uintptr_t base, addr, off, index;

    /* Get memory address */
    base = (mr_uintptr_t)slab->buf;
    addr = (mr_uintptr_t)mem;
    if ((!mem) || (slab->size == 0U) || (addr < base)) {
        return MR_UINT32_MAX;
    }

    /* Check memory offset without end-address overflow */
    off = addr - base;
    index = off / slab->size;
    if ((index >= slab->num) || ((off % slab->size) != 0U)) {
        return MR_UINT32_MAX;
    }
    return (mr_uint32_t)index;
}

void mr_slab_free(mr_slab_t *slab, void *mem) {
    mr_uint32_t index, i, bit;

    /* Get memory index */
    index = __mr_slab_ptr2index(slab, mem);
    if (index == MR_UINT32_MAX) {
        return;
    }

    /* Get bit index */
    bit = index % MR_SLAB_MAP_BITS;
    i = index / MR_SLAB_MAP_BITS;

    /* Free bit */
    mr_atomic_fetch_and(&slab->map[i], ~(mr_atomic_t)(1ULL << bit));
}

int mr_slab_ptr2index(mr_slab_t *slab, void *mem) {
    mr_uint32_t index;

    /* Get memory index */
    index = __mr_slab_ptr2index(slab, mem);
    if (index > (mr_uint32_t)MR_INT32_MAX) {
        return -1;
    }
    return (int)index;
}

void *mr_slab_index2ptr(mr_slab_t *slab, int index) {
    /* Check parameter */
    if ((index < 0) || ((mr_uint32_t)index >= slab->num)) {
        return MR_NULL;
    }

    /* Return memory */
    return slab->buf + ((mr_uintptr_t)index * slab->size);
}
