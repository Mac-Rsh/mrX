/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#if defined(MR_USE_MALLOC)
#include <mrX/libc/mr_malloc.h>

MR_TEST(malloc, free_basic) {
    mr_size_t usable;
    void *p;

    /* Prepare test data */
    p = MR_NULL;

    /* Allocate memory */
    p = mr_malloc(0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    if (p != MR_NULL) {
        mr_free(p);
        p = MR_NULL;
    }
    mr_free(MR_NULL);

    p = mr_malloc(128);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        goto _exit;
    }

    /* Check size of malloc usable */
    usable = mr_malloc_usable_size(p);
    MR_TEST_EXPECT_GE_UINT(usable, 128);
    if (usable < 128) {
        goto _exit;
    }

    usable = mr_malloc_usable_size(MR_NULL);
    MR_TEST_EXPECT_EQ_UINT(usable, 0);
    if (usable != 0) {
        goto _exit;
    }

    usable = mr_malloc_usable_size((mr_uint8_t *)p + 32);
    MR_TEST_EXPECT_EQ_UINT(usable, 0);
    if (usable != 0) {
        goto _exit;
    }
_exit:
    /* Free memory */
    mr_free(p);
}

MR_TEST(malloc, calloc_zero) {
    const mr_size_t n = 16, sz = 32;
    mr_size_t usable, i;
    void *p;

    p = MR_NULL;

    /* Allocate zeroed memory */
    p = mr_calloc(0, 0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    if (p != MR_NULL) {
        mr_free(p);
        p = MR_NULL;
    }

    p = mr_calloc(MR_SIZE_MAX >> 1, 1);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    if (p != MR_NULL) {
        mr_free(p);
        p = MR_NULL;
    }

    p = mr_calloc(n, sz);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        goto _exit;
    }

    /* Check size of malloc usable */
    usable = mr_malloc_usable_size(p);
    MR_TEST_EXPECT_GE_UINT(usable, n * sz);
    if (usable < (n * sz)) {
        goto _exit;
    }

    /* Verify all bytes are zero */
    for (i = 0; i < usable; ++i) {
        MR_TEST_EXPECT_EQ_INT(((mr_uint8_t *)p)[i], 0);
    }
_exit:
    /* Free memory */
    mr_free(p);
}

static void canary_fill(void *p, mr_size_t usable) {
    mr_uint8_t *data;
    mr_size_t i;

    for (data = (mr_uint8_t *)p, i = 0; i < usable; ++i) {
        data[i] = (mr_uint8_t)(i & 0xFFU);
    }
}

static int canary_verify(void *p, mr_size_t usable) {
    mr_uint8_t *data;
    mr_size_t i;

    for (data = (mr_uint8_t *)p, i = 0; i < usable; ++i) {
        if (data[i] != (mr_uint8_t)(i & 0xFFU)) {
            return 0;
        }
    }
    return 1;
}

MR_TEST(malloc, realloc_resize) {
    void *p1, *p2, *p3;

    /* Prepare test data */
    p1 = MR_NULL;
    p2 = MR_NULL;
    p3 = MR_NULL;

    /* Allocate memory */
    p1 = mr_malloc(64);
    if (p1 == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p1, MR_NULL);
        goto _exit;
    }
    canary_fill(p1, 64);

    /* Resize allocation */
    p2 = mr_realloc(p1, MR_SIZE_MAX >> 1);
    MR_TEST_EXPECT_EQ_PTR(p2, MR_NULL);
    if (p2 != MR_NULL) {
        p1 = MR_NULL;
        goto _exit;
    }

    p2 = mr_realloc(p1, 256);
    if (p2 == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p2, MR_NULL);
        goto _exit;
    }
    p1 = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(canary_verify(p2, 64), 1);
    if (!canary_verify(p2, 64)) {
        goto _exit;
    }

    p3 = mr_realloc(p2, 32);
    if (p3 == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p3, MR_NULL);
        goto _exit;
    }
    p2 = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(canary_verify(p3, 32), 1);
_exit:
    /* Free memory */
    mr_free(p1);
    mr_free(p2);
    mr_free(p3);
}

MR_TEST(malloc, frag_merge) {
    enum {
        NUM = 16,
        SZ = 128
    };
    void *arr[NUM];
    int i;

    /* Check fragment coalescing */
    for (i = 0; i < NUM; ++i) {
        arr[i] = MR_NULL;
    }

    /* Allocate all */
    for (i = 0; i < NUM; i++) {
        arr[i] = mr_malloc(SZ);
        if (arr[i] == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(arr[i], MR_NULL);
            goto _exit;
        }
    }

    /* Free every second block to create holes */
    for (i = 0; i < NUM; i += 2) {
        mr_free(arr[i]);
        arr[i] = MR_NULL;
    }

    /* Re-allocate holes (should reuse freed blocks) */
    for (i = 0; i < NUM; i += 2) {
        arr[i] = mr_malloc(SZ);
        if (arr[i] == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(arr[i], MR_NULL);
            goto _exit;
        }
    }

    /* Clean up */
_exit:
    /* Free test objects */
    for (i = 0; i < NUM; ++i) {
        mr_free(arr[i]);
    }
}

MR_TEST(malloc, malloc_max) {
    const mr_size_t huge = 3 * 1024;
    mr_size_t usable;
    void *p;

    /* Prepare test data */
    p = MR_NULL;

    /* Allocate memory */
    p = mr_malloc(MR_SIZE_MAX >> 1);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    if (p != MR_NULL) {
        mr_free(p);
        p = MR_NULL;
    }

    p = mr_malloc(huge);
    if (p != MR_NULL) {
        usable = mr_malloc_usable_size(p);
        MR_TEST_EXPECT_GE_UINT(usable, huge);
        if (usable < huge) {
            goto _exit;
        }
        canary_fill(p, usable);
        MR_TEST_EXPECT_EQ_INT(canary_verify(p, usable), 1);
    }
_exit:
    /* Free memory */
    mr_free(p);
}

MR_TEST(malloc, malloc_region) {
    static mr_uint8_t test_mem1[128];
    static mr_uint8_t test_mem2[256];
    mr_heap_info_t before;
    mr_heap_info_t after;
    const mr_heap_region_t regions[]
        = {{.address = test_mem1, .size = sizeof(test_mem1)},
           {.address = test_mem2, .size = sizeof(test_mem2)},
           {.address = MR_NULL, .size = 0}};

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
    mr_heap_region_add(regions);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_GT_UINT(after.total_bytes, before.total_bytes);
    MR_TEST_EXPECT_GT_UINT(after.free_bytes, before.free_bytes);
}

MR_TEST(malloc, region_too_small_skipped) {
    static mr_uint8_t tiny_mem[64];
    mr_heap_info_t before;
    mr_heap_info_t after;
    const mr_heap_region_t regions[]
        = {{.address = tiny_mem, .size = sizeof(tiny_mem)},
           {.address = MR_NULL, .size = 0}};

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
    mr_heap_region_add(regions);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.total_bytes, before.total_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.frag_num, before.frag_num);
}

MR_TEST(malloc, realloc_null) {
    void *p;

    /* Prepare test data */
    p = MR_NULL;

    /* Resize allocation */
    p = mr_realloc(MR_NULL, 64);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    canary_fill(p, 64);
    MR_TEST_EXPECT_EQ_INT(canary_verify(p, 64), 1);
    mr_free(p);
}

MR_TEST(malloc, heap_information) {
    mr_heap_info_t restored;
    mr_heap_info_t before;
    mr_heap_info_t after;
    void *p;

    /* Prepare test data */
    p = MR_NULL;

    /* Check heap information */
    before = mr_heap_information(MR_FALSE);
    MR_TEST_ASSERT_GE_UINT(before.total_bytes, before.free_bytes);
    MR_TEST_ASSERT_GE_UINT(before.free_bytes, before.max_free_bytes);

    /* Allocate memory */
    p = mr_malloc(256);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }

    /* Check heap information */
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_GT_UINT(after.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_LT_UINT(after.free_bytes, before.free_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.total_bytes, before.total_bytes);

    /* Free memory */
    mr_free(p);
    restored = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(restored.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(restored.free_bytes, before.free_bytes);
}

MR_TEST(malloc, realloc_same_size) {
    void *p1;
    void *p2;

    /* Prepare test data */
    p1 = MR_NULL;
    p2 = MR_NULL;

    /* Allocate memory */
    p1 = mr_malloc(48);
    if (p1 == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p1, MR_NULL);
        return;
    }
    canary_fill(p1, 48);

    /* Resize allocation */
    p2 = mr_realloc(p1, 48);
    if (p2 == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p2, MR_NULL);
        mr_free(p1);
        return;
    }
    MR_TEST_EXPECT_EQ_INT(canary_verify(p2, 48), 1);
    mr_free(p2);
}

static void deep_fill(void *p, mr_size_t size, mr_uint8_t seed) {
    mr_uint8_t *data;
    mr_size_t i;

    for (data = (mr_uint8_t *)p, i = 0; i < size; ++i) {
        data[i] = (mr_uint8_t)(seed + i * 29U);
    }
}

static int deep_verify(void *p, mr_size_t size, mr_uint8_t seed) {
    mr_uint8_t *data;
    mr_size_t i;

    for (data = (mr_uint8_t *)p, i = 0; i < size; ++i) {
        if (data[i] != (mr_uint8_t)(seed + i * 29U)) {
            return 0;
        }
    }
    return 1;
}

MR_TEST(malloc, small_sizes_alignment) {
    static const mr_size_t sizes[]
        = {1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 63, 64, 65, 95, 96, 97};
    mr_size_t usable, i;
    void *p;

    /* Allocate test objects */
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        p = mr_malloc(sizes[i]);
        if (p == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
            continue;
        }
        usable = mr_malloc_usable_size(p);
        MR_TEST_EXPECT_GE_UINT(usable, sizes[i]);
        /* Returned memory must be aligned to MR_ALIGN_SIZE */
        MR_TEST_EXPECT_EQ_UINT((mr_uintptr_t)p & (MR_ALIGN_SIZE - 1), 0);
        deep_fill(p, sizes[i], (mr_uint8_t)i);
        MR_TEST_EXPECT_EQ_INT(deep_verify(p, sizes[i], (mr_uint8_t)i), 1);
        mr_free(p);
    }
}

MR_TEST(malloc, blocks_no_overlap) {
    enum {
        NUM = 8,
        SZ = 8
    };
    void *arr[NUM];
    mr_size_t dup, i, j;

    /* Allocate test objects */
    for (i = 0; i < NUM; i++) {
        arr[i] = mr_malloc(SZ);
        if (arr[i] == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(arr[i], MR_NULL);
            arr[i] = MR_NULL;
        }
    }

    /* All pointers must be aligned */
    for (i = 0; i < NUM; i++) {
        if (arr[i] != MR_NULL) {
            MR_TEST_EXPECT_EQ_UINT((mr_uintptr_t)arr[i] & (MR_ALIGN_SIZE - 1),
                                   0);
        }
    }

    /* All pointers must be distinct */
    dup = 0;
    for (i = 0; i < NUM; i++) {
        for (j = i + 1; j < NUM; j++) {
            if ((arr[i] != MR_NULL) && (arr[j] != MR_NULL)
                && (arr[i] == arr[j])) {
                dup++;
            }
        }
    }
    MR_TEST_EXPECT_EQ_UINT(dup, 0);

    /* Each block keeps its own pattern */
    for (i = 0; i < NUM; i++) {
        if (arr[i] != MR_NULL) {
            deep_fill(arr[i], SZ, (mr_uint8_t)(0x40U + i));
        }
    }
    for (i = 0; i < NUM; i++) {
        if (arr[i] != MR_NULL) {
            MR_TEST_EXPECT_EQ_INT(
                deep_verify(arr[i], SZ, (mr_uint8_t)(0x40U + i)), 1);
        }
    }

    /* Free test objects */
    for (i = 0; i < NUM; i++) {
        mr_free(arr[i]);
    }
}

MR_TEST(malloc, edge_zero_requests) {
    void *p;

    /* Allocate memory */
    p = mr_malloc(0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    /* Check size of malloc usable */
    MR_TEST_EXPECT_EQ_UINT(mr_malloc_usable_size(MR_NULL), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_malloc_usable_size((void *)&p), 0);
}

MR_TEST(malloc, overflow_sizes) {
    void *p;

    /* Size alignment wraps to zero and must be rejected */
    p = mr_malloc(MR_SIZE_MAX);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    /* Allocate memory */
    p = mr_malloc(MR_SIZE_MAX - 7);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    /* Aligned size stays huge and must fail the search */
    p = mr_malloc(MR_SIZE_MAX - 8);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    /* Allocate memory */
    p = mr_malloc(MR_SIZE_MAX >> 1);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);
}

MR_TEST(malloc, free_null_noop) {
    mr_heap_info_t before;
    mr_heap_info_t after;

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
    mr_free(MR_NULL);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
}

MR_TEST(malloc, calloc_edge_sizes) {
    void *p;

    /* Allocate zeroed memory */
    p = mr_calloc(0, 8);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    p = mr_calloc(8, 0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    p = mr_calloc(MR_SIZE_MAX, 0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    p = mr_calloc(MR_SIZE_MAX, 2);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    p = mr_calloc(2, MR_SIZE_MAX);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    p = mr_calloc(MR_SIZE_MAX, MR_SIZE_MAX);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);
}

MR_TEST(malloc, realloc_zero_frees) {
    mr_heap_info_t before;
    mr_heap_info_t after;
    void *p, *q;

    /* realloc(MR_NULL, 0) must be a safe NULL */
    q = mr_realloc(MR_NULL, 0);
    MR_TEST_EXPECT_EQ_PTR(q, MR_NULL);

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
    p = mr_malloc(64);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    deep_fill(p, 64, 0x11);

    /* Size zero frees the block and returns NULL (implementation defined
     * return value, but the memory must not leak) */
    q = mr_realloc(p, 0);
    p = MR_NULL;
    MR_TEST_EXPECT_EQ_PTR(q, MR_NULL);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
}

MR_TEST(malloc, realloc_grow_shrink_prefix) {
    void *p, *q, *r;

    /* Allocate memory */
    p = mr_malloc(32);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    deep_fill(p, 32, 0x21);

    /* Resize allocation */
    q = mr_realloc(p, 320);
    if (q == MR_NULL) {
        /* realloc failure must keep the old block valid */
        MR_TEST_EXPECT_NE_PTR(q, MR_NULL);
        MR_TEST_EXPECT_EQ_INT(deep_verify(p, 32, 0x21), 1);
        mr_free(p);
        return;
    }
    p = MR_NULL;
    MR_TEST_EXPECT_EQ_INT(deep_verify(q, 32, 0x21), 1);
    MR_TEST_EXPECT_GE_UINT(mr_malloc_usable_size(q), 320);
    deep_fill(q, 320, 0x22);

    r = mr_realloc(q, 48);
    if (r == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(r, MR_NULL);
        mr_free(q);
        return;
    }
    q = MR_NULL;
    /* Only the first min(old, new) bytes are guaranteed */
    MR_TEST_EXPECT_EQ_INT(deep_verify(r, 48, 0x22), 1);
    mr_free(r);
}

MR_TEST(malloc, realloc_grow_in_place) {
    mr_heap_info_t before, after;
    mr_size_t sizes[] = {32, 32 + MR_HEAP_ALIGN_SIZE, 0};
    mr_size_t i;
    void *p, *q;

    /* Allocate the largest aligned block */
    before = mr_heap_information(MR_FALSE);
    sizes[2] = before.max_free_bytes & ~((mr_size_t)MR_HEAP_ALIGN_SIZE - 1);
    if (sizes[2] < 256) {
        MR_TEST_EXPECT_GE_UINT(sizes[2], 256);
        return;
    }
    p = mr_malloc(sizes[2]);
    if (!p) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    deep_fill(p, 32, 0x21);

    /* Shrink the block, then reclaim the tail in two steps */
    for (i = 0; i < 3; i++) {
        q = mr_realloc(p, sizes[i]);
        MR_TEST_EXPECT_EQ_PTR(q, p);
        if (!q) {
            break;
        }
        p = q;
        MR_TEST_EXPECT_EQ_INT(deep_verify(p, 32, 0x21), 1);
        MR_TEST_EXPECT_GE_UINT(mr_malloc_usable_size(p), sizes[i]);
    }
    mr_free(p);

    /* Check heap information */
    after = mr_heap_information(MR_FALSE);
    MR_TEST_EXPECT_EQ_UINT(after.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.frag_num, before.frag_num);
    MR_TEST_EXPECT_EQ_UINT(after.max_free_bytes, before.max_free_bytes);
}

MR_TEST(malloc, realloc_chain_growth) {
    mr_size_t size, old, i, k;
    void *p, *q;

    /* Allocate memory */
    size = 16;
    p = mr_malloc(size);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    deep_fill(p, size, 0x33);

    /* Allocate test objects */
    for (i = 0; i < 7; i++) {
        old = size;
        size = size * 2;
        q = mr_realloc(p, size);
        if (q == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(q, MR_NULL);
            mr_free(p);
            return;
        }
        MR_TEST_EXPECT_EQ_INT(deep_verify(q, old, 0x33), 1);
        /* Extend the pattern over the newly grown region, the verify
           helper indexes the pattern by absolute position so the fill
           must continue the sequence instead of restarting it */
        for (k = old; k < size; k++) {
            ((mr_uint8_t *)q)[k] = (mr_uint8_t)(0x33 + k * 29U);
        }
        p = q;
    }
    MR_TEST_EXPECT_EQ_INT(deep_verify(p, size, 0x33), 1);
    mr_free(p);
}

MR_TEST(malloc, frag_coalesce_restore) {
    mr_heap_info_t base;
    mr_heap_info_t end;
    void *a, *b, *c;

    /* Prepare test data */
    a = MR_NULL;
    b = MR_NULL;
    c = MR_NULL;

    /* Check heap information */
    base = mr_heap_information(MR_TRUE);
    a = mr_malloc(128);
    b = mr_malloc(128);
    c = mr_malloc(128);
    if ((a == MR_NULL) || (b == MR_NULL) || (c == MR_NULL)) {
        MR_TEST_EXPECT_NE_PTR(a, MR_NULL);
        MR_TEST_EXPECT_NE_PTR(b, MR_NULL);
        MR_TEST_EXPECT_NE_PTR(c, MR_NULL);
        goto _exit;
    }

    /* Free in scattered order to exercise both side merges */
    mr_free(b);
    b = MR_NULL;
    mr_free(a);
    a = MR_NULL;
    mr_free(c);
    c = MR_NULL;

    /* Check heap information */
    end = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(end.used_bytes, base.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(end.free_bytes, base.free_bytes);
    /* All fragments must merge back into the original free block */
    MR_TEST_EXPECT_EQ_UINT(end.frag_num, base.frag_num);
_exit:
    /* Free memory */
    mr_free(a);
    mr_free(b);
    mr_free(c);
}

MR_TEST(malloc, heap_info_invariants) {
    mr_heap_info_t before;
    mr_heap_info_t during;
    mr_heap_info_t after;
    void *p;

    /* Check heap information */
    before = mr_heap_information(MR_FALSE);
    MR_TEST_EXPECT_EQ_UINT(before.used_bytes + before.free_bytes,
                           before.total_bytes);
    MR_TEST_EXPECT_GE_UINT(before.free_bytes, before.max_free_bytes);
    MR_TEST_EXPECT_LE_UINT(before.frag_ratio, 1000);
    MR_TEST_EXPECT_LE_UINT(before.disp_kb_ratio, 1000);

    /* Allocate memory */
    p = mr_malloc(512);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    during = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(during.total_bytes, before.total_bytes);
    /* Used growth must match free drop exactly */
    MR_TEST_EXPECT_EQ_UINT(during.used_bytes - before.used_bytes,
                           before.free_bytes - during.free_bytes);

    /* Free memory */
    mr_free(p);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.used_bytes, before.used_bytes);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
}

MR_TEST(malloc, fail_count_tracks) {
    mr_heap_info_t before;
    mr_heap_info_t after;
    void *p;

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);
    p = mr_malloc(MR_SIZE_MAX >> 1);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    mr_free(p);

    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.fail_count, before.fail_count + 1);
}

MR_TEST(malloc, usable_region_writable) {
    mr_size_t usable;
    void *p;

    /* Allocate memory */
    p = mr_malloc(200);
    if (p == MR_NULL) {
        MR_TEST_EXPECT_NE_PTR(p, MR_NULL);
        return;
    }
    usable = mr_malloc_usable_size(p);
    MR_TEST_EXPECT_GE_UINT(usable, 200);
    deep_fill(p, usable, 0x77);
    MR_TEST_EXPECT_EQ_INT(deep_verify(p, usable, 0x77), 1);
    mr_free(p);

    /* Magic check makes the freed block report zero usable size */
    MR_TEST_EXPECT_EQ_UINT(mr_malloc_usable_size(p), 0);
}

MR_TEST(malloc, alloc_free_churn) {
    enum {
        NUM = 24
    };
    void *arr[NUM];
    mr_size_t size, i;

    /* Check allocation churn */
    for (i = 0; i < NUM; i++) {
        arr[i] = MR_NULL;
    }

    /* Allocate test objects */
    for (i = 0; i < NUM; i++) {
        size = 16 * (i % 5 + 1);
        arr[i] = mr_malloc(size);
        if (arr[i] == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(arr[i], MR_NULL);
            goto _exit;
        }
        deep_fill(arr[i], size, (mr_uint8_t)(i * 3U + 7U));
    }

    /* Punch holes */
    for (i = 0; i < NUM; i += 3) {
        mr_free(arr[i]);
        arr[i] = MR_NULL;
    }

    /* Refill holes with different sizes and patterns */
    for (i = 0; i < NUM; i += 3) {
        size = 32 * (i % 4 + 1);
        arr[i] = mr_malloc(size);
        if (arr[i] == MR_NULL) {
            MR_TEST_EXPECT_NE_PTR(arr[i], MR_NULL);
            goto _exit;
        }
        deep_fill(arr[i], size, (mr_uint8_t)(i * 5U + 11U));
    }

    /* Every live block must still hold its own pattern */
    for (i = 0; i < NUM; i++) {
        if (i % 3 != 0) {
            size = 16 * (i % 5 + 1);
        } else {
            size = 32 * (i % 4 + 1);
        }
        if (arr[i] != MR_NULL) {
            MR_TEST_EXPECT_EQ_INT(
                deep_verify(
                    arr[i], size,
                    (mr_uint8_t)(i % 3 != 0 ? i * 3U + 7U : i * 5U + 11U)),
                1);
        }
    }
_exit:
    /* Free test objects */
    for (i = 0; i < NUM; i++) {
        mr_free(arr[i]);
    }
}

MR_TEST(malloc, eight_byte_alignment_and_realloc_shrink) {
    mr_heap_info_t before, shrunk, after;
    void *p, *q;

    /* Check heap information */
    before = mr_heap_information(MR_TRUE);

    /* Allocate memory */
    p = mr_malloc(256);
    MR_TEST_ASSERT_NE_PTR(p, MR_NULL);
    MR_TEST_EXPECT_EQ_UINT((mr_uintptr_t)p & 7U, 0U);
    deep_fill(p, 256, 0x42);

    /* Shrinking in-place keeps the pointer and prefix intact */
    q = mr_realloc(p, 32);
    MR_TEST_ASSERT_EQ_PTR(q, p);
    MR_TEST_EXPECT_EQ_INT(deep_verify(q, 32, 0x42), 1);
    shrunk = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_GT_UINT(shrunk.free_bytes, before.free_bytes - 256U);

    /* Realloc to size 0 frees the block and returns NULL */
    p = mr_realloc(q, 0);
    MR_TEST_EXPECT_EQ_PTR(p, MR_NULL);
    after = mr_heap_information(MR_TRUE);
    MR_TEST_EXPECT_EQ_UINT(after.free_bytes, before.free_bytes);
}
#endif /* defined(MR_USE_MALLOC) */
#endif /* defined(MR_USE_TEST) */
