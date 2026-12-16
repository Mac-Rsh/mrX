/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/libc/mr_malloc.h>
#if defined(MR_USE_MALLOC)
#include <mrX/port/mr_port_irq.h>
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_string.h>

/* Heap memory */
#if !defined(MR_CFG_HEAP_SIZE)
#define MR_CFG_HEAP_SIZE                (4 * 1024)
#endif /* !defined(MR_CFG_HEAP_SIZE) */
#if (MR_CFG_HEAP_SIZE < 32)
#error "Heap size is too small(must >= 32)"
#endif /* (MR_CFG_HEAP_SIZE < 32) */
static mr_uint8_t MR_ALIGN(MR_HEAP_ALIGN_SIZE) __heap[MR_CFG_HEAP_SIZE];
/* Heap block head */
static mr_heap_block_t __heap_blk_head = {.next = MR_NULL};
/* Heap information */
static mr_heap_info_t __heap_info;

/* Heap definition */
#define HEAP_ALIGN(_val, _ali)          (((_val) + (_ali) - 1) & ~((_ali) - 1))
#define HEAP_SPLIT_THRESHOLD            (sizeof(mr_heap_block_t) << 2)

static void heap_insert_block(mr_heap_block_t *blk) {
    mr_heap_block_t *prev, *next;
    mr_uintptr_t end;
    mr_size_t size;

    /* Search for the previous block */
    for (prev = &__heap_blk_head; prev->next; prev = prev->next) {
        if ((mr_uintptr_t)(prev->next) < (mr_uintptr_t)blk) {
            continue;
        }
        break;
    }
    next = prev->next;

    /* Insert one free fragment */
    __heap_info.frag_num++;

    /* Merge with the previous block */
    if (prev != &__heap_blk_head) {
        size = sizeof(mr_heap_block_t) + prev->size;
        end = (mr_uintptr_t)prev + size;
        if (end == (mr_uintptr_t)blk) {
            prev->size += blk->size + sizeof(mr_heap_block_t);
            blk = prev;

            /* Decrease fragment number */
            __heap_info.frag_num--;
        }
    }

    /* Link the block to the next block */
    if (blk != prev) {
        blk->next = next;
    }

    /* Merge with the next block */
    if (next) {
        size = sizeof(mr_heap_block_t) + blk->size;
        end = (mr_uintptr_t)blk + size;
        if (end == (mr_uintptr_t)next) {
            blk->size += next->size + sizeof(mr_heap_block_t);
            blk->next = next->next;

            /* Decrease fragment number */
            __heap_info.frag_num--;
        }
    }

    /* Insert the block */
    if (blk != prev) {
        prev->next = blk;
    }
}

void *mr_malloc(mr_size_t size) {
    mr_heap_block_t *prev, *blk, *new;
    mr_size_t res;
    void *mem;
    int mask;

    /* Check parameter */
    if (size == 0) {
        return MR_NULL;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check whether the heap is empty */
    prev = &__heap_blk_head;
    if (!prev->next) {
        mem = MR_NULL;
        goto _exit;
    }

    /* Align the size */
    size = HEAP_ALIGN(size, MR_HEAP_ALIGN_SIZE);
    if (size == 0) {
        /* Overflow */
        mem = MR_NULL;
        goto _exit;
    }

    /* Search for and take blocks that match the criteria */
    for (blk = prev->next; blk->size < size; blk = blk->next) {
        if (!blk->next) {
            mem = MR_NULL;
            goto _exit;
        }
        prev = blk;
    }

    /* Allocate memory */
    mem = (mr_uint8_t *)blk + sizeof(mr_heap_block_t);
    res = blk->size - size;
    prev->next = blk->next;
    blk->next = MR_NULL;
    blk->magic = MR_HEAP_MAGIC;

    /* Remove one free fragment */
    __heap_info.frag_num--;

    /* Check whether we need to allocate a new block */
    if (res > HEAP_SPLIT_THRESHOLD) {
        /* Shrink the old block */
        blk->size = size;

        /* Set the new block information */
        new = (mr_heap_block_t *)((mr_uint8_t *)mem + size);
        new->size = res - sizeof(mr_heap_block_t);
        new->next = MR_NULL;
        new->magic = ~MR_HEAP_MAGIC;

        /* Insert the new block */
        heap_insert_block(new);
    }

    /* Update used & free bytes */
    __heap_info.used_bytes += blk->size;
    __heap_info.free_bytes -= blk->size;
_exit:
    /* Increase fail count */
    if (!mem) {
        __heap_info.fail_count++;
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return mem;
}

void mr_free(void *mem) {
    mr_heap_block_t *blk;
    int mask;

    /* Check parameter */
    if (!mem) {
        return;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check the block */
    blk = (mr_heap_block_t *)((mr_uint8_t *)mem - sizeof(mr_heap_block_t));
    MR_ASSERT(blk->magic == MR_HEAP_MAGIC);
    if (blk->magic == MR_HEAP_MAGIC) {
        /* Update used & free bytes */
        __heap_info.used_bytes -= blk->size;
        __heap_info.free_bytes += blk->size;

        /* Mark the block as free */
        blk->magic = ~MR_HEAP_MAGIC;

        /* Insert the free block */
        heap_insert_block(blk);
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);
}

mr_size_t mr_malloc_usable_size(void *mem) {
    mr_heap_block_t *blk;

    /* Check parameter */
    if (!mem) {
        return 0;
    }

    /* Get the block information */
    blk = (mr_heap_block_t *)((mr_uint8_t *)mem - sizeof(mr_heap_block_t));
    if (blk->magic != MR_HEAP_MAGIC) {
        return 0;
    }
    return blk->size;
}

void *mr_calloc(mr_size_t num, mr_size_t size) {
    mr_size_t total;
    void *mem;

    /* Calculate the total size */
    if ((num != 0) && (size > MR_SIZE_MAX / num)) {
        /* Overflow */
        return MR_NULL;
    }
    total = num * size;
    if (total == 0) {
        return MR_NULL;
    }

    /* Allocate memory */
    mem = mr_malloc(total);
    if (!mem) {
        /* Not enough memory */
        return MR_NULL;
    }

    /* Set the memory to 0 */
    mr_memset(mem, 0, total);
    return mem;
}

void *mr_realloc(void *mem, mr_size_t size) {
    mr_heap_block_t *blk, *tail, *prev, *next;
    mr_size_t old_size, aligned, res;
    mr_uintptr_t end;
    void *new;
    int mask;

    /* Free when target size is zero */
    if (size == 0) {
        mr_free(mem);
        return MR_NULL;
    }

    /* Allocate when source pointer is null */
    if (!mem) {
        return mr_malloc(size);
    }

    /* Align the size */
    aligned = HEAP_ALIGN(size, MR_HEAP_ALIGN_SIZE);
    if (aligned == 0) {
        return MR_NULL;
    }

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* Check the block */
    blk = (mr_heap_block_t *)((mr_uint8_t *)mem - sizeof(mr_heap_block_t));
    if (blk->magic != MR_HEAP_MAGIC) {
        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return MR_NULL;
    }

    /* Try shrinking in-place */
    old_size = blk->size;
    if (aligned <= old_size) {
        res = old_size - aligned;
        if (res > HEAP_SPLIT_THRESHOLD) {
            /* Shrink the old block */
            blk->size = aligned;

            /* Set the new block information */
            tail = (mr_heap_block_t *)((mr_uint8_t *)mem + aligned);
            tail->size = res - sizeof(mr_heap_block_t);
            tail->next = MR_NULL;
            tail->magic = ~MR_HEAP_MAGIC;

            /* Update used & free bytes */
            __heap_info.used_bytes -= (res);
            __heap_info.free_bytes += (res);

            /* Insert the new block */
            heap_insert_block(tail);
        }

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return mem;
    }

    /* Find adjacent free block */
    end = (mr_uintptr_t)mem + old_size;
    prev = &__heap_blk_head;
    while ((prev->next != MR_NULL) && ((mr_uintptr_t)prev->next < end)) {
        prev = prev->next;
    }
    next = prev->next;

    /* Check whether the block can grow */
    if ((next != MR_NULL) && ((mr_uintptr_t)next == end)
        && ((old_size + sizeof(mr_heap_block_t) + next->size) >= aligned)) {
        /* Merge adjacent free block */
        blk->size += sizeof(mr_heap_block_t) + next->size;
        prev->next = next->next;

        /* Calculate remaining size */
        res = blk->size - aligned;
        if (res > HEAP_SPLIT_THRESHOLD) {
            /* Split remaining free block */
            blk->size = aligned;
            tail = (mr_heap_block_t *)((mr_uint8_t *)mem + aligned);
            tail->size = res - sizeof(mr_heap_block_t);
            tail->next = prev->next;
            tail->magic = ~MR_HEAP_MAGIC;
            prev->next = tail;
        } else {
            /* Remove free fragment */
            __heap_info.frag_num--;
        }

        /* Update heap information */
        __heap_info.used_bytes += blk->size - old_size;
        __heap_info.free_bytes -= blk->size - old_size;

        /* Enable interrupt */
        mr_port_irq_enable(mask);
        return mem;
    }

    /* Enable interrupt */
    mr_port_irq_enable(mask);

    /* Reallocate memory */
    new = mr_malloc(size);
    if (!new) {
        /* Not enough memory */
        return MR_NULL;
    }

    /* Copy the memory data to the new memory */
    mr_memcpy(new, mem, old_size < size ? old_size : size);

    /* Free the old memory */
    mr_free(mem);
    return new;
}

static mr_heap_block_t *heap_block_make(mr_ptr_t mem, mr_size_t size) {
    mr_heap_block_t *blk;
    mr_uintptr_t offset;

    /* Set the block information */
    blk = (mr_heap_block_t *)HEAP_ALIGN((mr_uintptr_t)mem, MR_HEAP_ALIGN_SIZE);
    offset = (mr_uintptr_t)blk - (mr_uintptr_t)mem;
    size = size - sizeof(mr_heap_block_t);
    blk->size = size - offset;
    blk->next = MR_NULL;
    blk->magic = ~MR_HEAP_MAGIC;
    return blk;
}

void mr_heap_region_add(const mr_heap_region_t *regions) {
    mr_heap_block_t *blk, *blk_head;
    const mr_heap_region_t *rgn;
    mr_ptr_t mem;

    for (rgn = regions; rgn->address && (rgn->size > 0); rgn++) {
        /* Check whether the block is too small */
        if (rgn->size < ((HEAP_SPLIT_THRESHOLD * 2) + MR_HEAP_ALIGN_SIZE)) {
            continue;
        }

        /* Make a head block and an isolation belt */
        blk_head = heap_block_make(rgn->address, rgn->size);
        mem = (mr_uint8_t *)blk_head + sizeof(mr_heap_block_t);
        mem = (mr_uint8_t *)mem + MR_HEAP_ALIGN_SIZE;
        blk_head->size -= MR_HEAP_ALIGN_SIZE;

        /* Make a new block */
        blk = heap_block_make(mem, blk_head->size);
        blk_head->size = 0;

        /* Update heap information once */
        if (blk->size > 0) {
            __heap_info.total_bytes += blk->size;
            __heap_info.free_bytes += blk->size;
        }

        /* Insert the blocks */
        heap_insert_block(blk);
    }
}

static void heap_information_full_update(mr_heap_info_t *info) {
    mr_size_t free_max_bytes, free_cnt;
    mr_heap_block_t *blk;
    mr_uint64_t ratio;

    /* Get the full information */
    for (free_max_bytes = 0, free_cnt = 0, blk = __heap_blk_head.next; blk;
         blk = blk->next) {
        if (blk->size > free_max_bytes) {
            free_max_bytes = blk->size;
        }
        free_cnt++;
    }
    if (info->free_bytes > 0) {
        /* Calculate dispersion ratio with a wider intermediate */
        ratio = ((mr_uint64_t)free_cnt * 102400ULL)
              / (mr_uint64_t)info->free_bytes;
        if (ratio > 1000ULL) {
            ratio = 1000ULL;
        }
        info->disp_kb_ratio = (mr_size_t)ratio;

        /* Calculate fragmentation ratio with a wider intermediate */
        ratio = ((mr_uint64_t)free_max_bytes * 1000ULL)
              / (mr_uint64_t)info->free_bytes;
        if (ratio > 1000ULL) {
            ratio = 1000ULL;
        }
        info->frag_ratio = 1000U - (mr_size_t)ratio;
    } else {
        info->disp_kb_ratio = 0U;
        info->frag_ratio = 0U;
    }
    info->max_free_bytes = free_max_bytes;
}

mr_heap_info_t mr_heap_information(mr_bool_t lazy) {
    mr_heap_info_t info;
    int mask;

    /* Disable interrupt */
    mask = mr_port_irq_disable();

    /* It's too time-consuming. I can only be lazy */
    if (!lazy) {
        /* Update the full information */
        heap_information_full_update(&__heap_info);
    }

    /* Copy heap information */
    info = __heap_info;

    /* Enable interrupt */
    mr_port_irq_enable(mask);
    return info;
}

void mr_libc_malloc_init(void) {
    mr_heap_block_t *blk;

    /* Make the first block */
    blk = heap_block_make(__heap, sizeof(__heap));

    /* Init heap information */
    if (blk->size > 0) {
        __heap_info.total_bytes = blk->size;
        __heap_info.free_bytes = blk->size;
        __heap_info.frag_num = 1;
    }

    /* Insert the first block */
    __heap_blk_head.next = blk;
    __heap_blk_head.size = 0;
}
#endif /* defined(MR_USE_MALLOC) */
