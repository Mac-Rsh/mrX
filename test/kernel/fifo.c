/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_fifo.h>
#include <mrX/libc/mr_string.h>
#if defined(MR_USE_TEST_PTHREAD)
#include <pthread.h>
#include <mrX/kernel/mr_spinlock.h>
#include <mrX/libc/mr_atomic.h>
#endif /* defined(MR_USE_TEST_PTHREAD) */

/* Helpers */

typedef struct {
    int id;
} test_elem_t;

static test_elem_t big_buf[1024];

MR_TEST(fifo, init) {
    mr_uint8_t buf[128];
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, sizeof(buf) / sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_FALSE);
}

MR_TEST(fifo, alloc_free) {
    mr_uint32_t cap;
    mr_fifo_t fifo;

    fifo = (mr_fifo_t){0};

    /* Allocate fifo */
    cap = mr_fifo_alloc(&fifo, 8, sizeof(test_elem_t));
    MR_TEST_EXPECT_EQ_UINT(cap, 8);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_len(&fifo), 0);

    /* Free fifo */
    mr_fifo_free(&fifo);
    MR_TEST_EXPECT_EQ_PTR(fifo.buf, MR_NULL);

    /* Allocate fifo */
    cap = mr_fifo_alloc(&fifo, 7, sizeof(test_elem_t));
    MR_TEST_EXPECT_EQ_UINT(cap, 7);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_len(&fifo), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_size(&fifo), 7);

    /* Free fifo */
    mr_fifo_free(&fifo);
    MR_TEST_EXPECT_EQ_PTR(fifo.buf, MR_NULL);

#if defined(MR_USE_MALLOC)
    /* Allocate fifo */
    cap = mr_fifo_alloc(&fifo, MR_UINT32_MAX >> 1, 1);
    MR_TEST_EXPECT_EQ_UINT(cap, 0);
#endif /* defined(MR_USE_MALLOC) */

    mr_fifo_free(&fifo);
}

MR_TEST(fifo, boundary_init_alloc) {
    mr_uint8_t buf[8];
    test_elem_t elem;
    test_elem_t out;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init test data */
    elem = (test_elem_t){.id = 1};
    fifo = (mr_fifo_t){0};

    /* Check invalid fifo sizes */
    cap = mr_fifo_init(&fifo, buf, 0, sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, 0);
    MR_TEST_ASSERT_EQ_INT(fifo.elemsz, 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_push(&fifo, &elem), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_pop(&fifo, &out), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_write(&fifo, &elem, 1), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_peek(&fifo, &out, 1), 0);

    cap = mr_fifo_init(&fifo, buf, 2, sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, 0);
    MR_TEST_ASSERT_EQ_INT(fifo.elemsz, 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    cap = mr_fifo_init(&fifo, buf, sizeof(buf), 0);
    MR_TEST_ASSERT_EQ_INT(cap, 0);
    MR_TEST_ASSERT_EQ_INT(fifo.elemsz, 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    cap = mr_fifo_init(&fifo, MR_NULL, sizeof(buf), sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, 0);
    MR_TEST_ASSERT_EQ_INT(fifo.elemsz, 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    /* Check invalid allocation */
    cap = mr_fifo_alloc(&fifo, 0, sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, 0);

    cap = mr_fifo_alloc(&fifo, 8, 0);
    MR_TEST_ASSERT_EQ_INT(cap, 0);

#if defined(MR_USE_MALLOC)
    cap = mr_fifo_alloc(&fifo, (MR_UINT32_MAX / sizeof(test_elem_t)) + 1,
                        sizeof(test_elem_t));
    MR_TEST_ASSERT_EQ_INT(cap, 0);
#endif /* defined(MR_USE_MALLOC) */
}

MR_TEST(fifo, push_pop) {
    mr_uint8_t buf[128];
    test_elem_t out;
    mr_uint32_t ret;
    mr_fifo_t fifo;
    test_elem_t in;

    /* Init fifo */
    in.id = 42;
    mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Push fifo data */
    ret = mr_fifo_push(&fifo, &in);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 1);

    /* Pop fifo data */
    ret = mr_fifo_pop(&fifo, &out);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 42);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 0);
}

MR_TEST(fifo, fill_empty) {
    mr_uint8_t buf[128];
    mr_uint32_t cap;
    mr_fifo_t fifo;
    mr_uint32_t i;
    test_elem_t e;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Fill fifo */
    for (i = 0; i < cap; ++i) {
        e.id = (int)i;
        MR_TEST_ASSERT_EQ_INT(mr_fifo_push(&fifo, &e), 1);
    }
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), cap);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_push(&fifo, &e), 0);

    /* Drain fifo */
    for (i = 0; i < cap; ++i) {
        MR_TEST_ASSERT_EQ_INT(mr_fifo_pop(&fifo, &e), 1);
        MR_TEST_ASSERT_EQ_INT(e.id, (int)i);
    }
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_pop(&fifo, &e), 0);
}

MR_TEST(fifo, write_read) {
    mr_uint8_t buf[128];
    test_elem_t src[4];
    test_elem_t dst[4];
    mr_uint32_t ret;
    mr_fifo_t fifo;

    /* Init fifo */
    mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Write fifo data */
    src[0].id = 1;
    src[1].id = 2;
    src[2].id = 3;
    src[3].id = 4;
    ret = mr_fifo_write(&fifo, src, 4);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 4);

    /* Read fifo data */
    ret = mr_fifo_read(&fifo, dst, 4);
    MR_TEST_ASSERT_EQ_INT(ret, 4);
    MR_TEST_ASSERT_EQ_INT(dst[0].id, 1);
    MR_TEST_ASSERT_EQ_INT(dst[1].id, 2);
    MR_TEST_ASSERT_EQ_INT(dst[2].id, 3);
    MR_TEST_ASSERT_EQ_INT(dst[3].id, 4);

    /* Write fifo data */
    MR_TEST_ASSERT_EQ_INT(mr_fifo_write(&fifo, MR_NULL, 0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_write(&fifo, big_buf, 1024),
                          sizeof(buf) / sizeof(test_elem_t));
}

MR_TEST(fifo, peek) {
    mr_uint8_t buf[128];
    test_elem_t out;
    mr_uint32_t ret;
    mr_fifo_t fifo;
    test_elem_t in;

    /* Init fifo */
    mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Push fifo data */
    in.id = 99;
    mr_fifo_push(&fifo, &in);

    /* Peek fifo data */
    ret = mr_fifo_peek(&fifo, &out, 1);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 99);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 1);

    /* Pop fifo data */
    ret = mr_fifo_pop(&fifo, &out);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 0);

    /* Peek fifo data */
    MR_TEST_ASSERT_EQ_INT(mr_fifo_peek(&fifo, MR_NULL, 0), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_peek(&fifo, big_buf, 1024), 0);
}

MR_TEST(fifo, skip) {
    mr_uint8_t buf[128];
    test_elem_t e[3];
    test_elem_t rem;
    mr_uint32_t ret;
    mr_fifo_t fifo;

    /* Init fifo */
    mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Prepare test data */
    e[0].id = 1;
    e[1].id = 2;
    e[2].id = 3;

    /* Write fifo data */
    mr_fifo_write(&fifo, e, 3);
    ret = mr_fifo_skip(&fifo, 2);
    MR_TEST_ASSERT_EQ_INT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 1);

    /* Pop fifo data */
    ret = mr_fifo_pop(&fifo, &rem);
    MR_TEST_ASSERT_EQ_INT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(rem.id, 3);
}

MR_TEST(fifo, overwrite) {
    mr_uint8_t buf[128];
    test_elem_t src[4];
    test_elem_t dst[2];
    test_elem_t elem;
    mr_uint32_t cap;
    mr_fifo_t fifo;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Fill fifo */
    for (i = 0; i < cap; ++i) {
        elem.id = (int)i;
        mr_fifo_push(&fifo, &elem);
    }
    src[0].id = 100;
    src[1].id = 101;
    mr_fifo_overwrite(&fifo, src, 2);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), cap);

    /* Skip fifo data */
    mr_fifo_skip(&fifo, cap - 2);
    mr_fifo_read(&fifo, dst, 2);
    MR_TEST_ASSERT_EQ_INT(dst[0].id, 100);
    MR_TEST_ASSERT_EQ_INT(dst[1].id, 101);

    /* Overwrite fifo data */
    MR_TEST_ASSERT_EQ_INT(mr_fifo_overwrite(&fifo, big_buf, 1024), 32);
}

MR_TEST(fifo, reset) {
    mr_uint8_t buf[128];
    mr_fifo_t fifo;
    test_elem_t e;

    /* Init fifo */
    mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Push fifo data */
    e.id = 11;
    mr_fifo_push(&fifo, &e);
    mr_fifo_reset(&fifo);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, empty_full) {
    mr_uint8_t buf[128];
    mr_uint32_t cap;
    mr_fifo_t fifo;
    test_elem_t e;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Fill fifo */
    for (i = 0; i < cap; ++i) {
        e.id = (int)i;
        MR_TEST_ASSERT_EQ_INT(mr_fifo_push(&fifo, &e), 1);
    }
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);

    /* Drain fifo */
    for (i = 0; i < cap; ++i) {
        MR_TEST_ASSERT_EQ_INT(mr_fifo_pop(&fifo, &e), 1);
    }
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, avail_len) {
    mr_uint8_t buf[128];
    mr_uint32_t cap;
    mr_fifo_t fifo;
    test_elem_t e;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Fill fifo */
    for (i = 0; i < cap; ++i) {
        e.id = (int)i;
        mr_fifo_push(&fifo, &e);
        MR_TEST_ASSERT_EQ_INT(mr_fifo_len(&fifo), i + 1);
        MR_TEST_ASSERT_EQ_INT(mr_fifo_avail(&fifo), cap - i - 1);
    }
}

MR_TEST(fifo, claim_finish) {
    mr_uint8_t buf[128];
    mr_uint32_t cap;
    mr_uint32_t ret;
    mr_fifo_t fifo;
    mr_uint8_t *p;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));

    /* Claim writable space */
    ret = mr_fifo_write_claim(&fifo, 0, (void **)&p, cap / 2);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);
    mr_memset(p, '#', ret);
    ret = mr_fifo_write_finish(&fifo, ret);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);

    /* Claim readable data */
    ret = mr_fifo_read_claim(&fifo, 0, (void **)&p, cap / 2);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);
    for (i = 0; i < ret; i++) {
        MR_TEST_ASSERT_EQ_UINT(p[i], '#');
    }
    mr_fifo_read_finish(&fifo, ret);

    /* Claim writable space */
    ret = mr_fifo_write_claim(&fifo, 0, (void **)&p, cap + 1);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);
    ret = mr_fifo_write_finish(&fifo, ret);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);

    ret = mr_fifo_write_claim(&fifo, 0, (void **)&p, cap / 4);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 4);
    ret = mr_fifo_write_claim(&fifo, ret, (void **)&p, cap / 4);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 4);
    mr_fifo_write_finish(&fifo, cap / 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), cap);

    /* Claim overwrite space */
    ret = mr_fifo_overwrite_claim(&fifo, 0, (void **)&p, cap);
    MR_TEST_ASSERT_EQ_UINT(ret, cap / 2);
}

MR_TEST(fifo, wrap) {
    mr_uint8_t buf[32];
    test_elem_t elem;
    mr_uint32_t cap;
    mr_fifo_t fifo;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));
    MR_TEST_ASSERT_GE_UINT(cap, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_size(&fifo), cap);

    /* Fill fifo */
    for (i = 0; i < cap; i++) {
        elem.id = (int)i;
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &elem), 1);
    }
    for (i = 0; i < (cap / 2); i++) {
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &elem), 1);
        MR_TEST_ASSERT_EQ_INT(elem.id, (int)i);
    }
    for (i = cap; i < (cap + (cap / 2)); i++) {
        elem.id = (int)i;
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &elem), 1);
    }
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), cap);
    for (i = cap / 2; i < (cap + (cap / 2)); i++) {
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &elem), 1);
        MR_TEST_ASSERT_EQ_INT(elem.id, (int)i);
    }
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, bulk_read_peek_wrap) {
    mr_uint8_t buf[4 * sizeof(test_elem_t)];
    test_elem_t first[] = {{.id = 1}, {.id = 2}, {.id = 3}};
    test_elem_t second[] = {{.id = 4}, {.id = 5}, {.id = 6}};
    test_elem_t discarded[2];
    test_elem_t peeked[4];
    test_elem_t read[4];
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t)), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, first, MR_ARRAY_SIZE(first)),
                           MR_ARRAY_SIZE(first));
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_read(&fifo, discarded, MR_ARRAY_SIZE(discarded)),
        MR_ARRAY_SIZE(discarded));
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, second, MR_ARRAY_SIZE(second)),
                           MR_ARRAY_SIZE(second));

    /* Peek fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_peek(&fifo, peeked, MR_ARRAY_SIZE(peeked)),
                           MR_ARRAY_SIZE(peeked));
    MR_TEST_ASSERT_EQ_INT(peeked[0].id, 3);
    MR_TEST_ASSERT_EQ_INT(peeked[1].id, 4);
    MR_TEST_ASSERT_EQ_INT(peeked[2].id, 5);
    MR_TEST_ASSERT_EQ_INT(peeked[3].id, 6);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);

    /* Read fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, read, MR_ARRAY_SIZE(read)),
                           MR_ARRAY_SIZE(read));
    MR_TEST_ASSERT_EQ_INT(read[0].id, 3);
    MR_TEST_ASSERT_EQ_INT(read[1].id, 4);
    MR_TEST_ASSERT_EQ_INT(read[2].id, 5);
    MR_TEST_ASSERT_EQ_INT(read[3].id, 6);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, claim_finish_wrap) {
    mr_uint8_t buf[4 * sizeof(test_elem_t)];
    test_elem_t initial[] = {{.id = 1}, {.id = 2}, {.id = 3}};
    test_elem_t discarded[2];
    test_elem_t result[4];
    test_elem_t *claimed;
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t)), 4);
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_write(&fifo, initial, MR_ARRAY_SIZE(initial)),
        MR_ARRAY_SIZE(initial));
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_read(&fifo, discarded, MR_ARRAY_SIZE(discarded)),
        MR_ARRAY_SIZE(discarded));

    /* Claim writable space */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&claimed, 3),
                           1);
    claimed[0].id = 4;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 1, (void **)&claimed, 2),
                           2);
    claimed[0].id = 5;
    claimed[1].id = 6;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&fifo, 3), 3);

    /* Finish fifo read */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read_claim(&fifo, 0, (void **)&claimed, 4),
                           2);
    MR_TEST_ASSERT_EQ_INT(claimed[0].id, 3);
    MR_TEST_ASSERT_EQ_INT(claimed[1].id, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read_claim(&fifo, 2, (void **)&claimed, 2),
                           2);
    MR_TEST_ASSERT_EQ_INT(claimed[0].id, 5);
    MR_TEST_ASSERT_EQ_INT(claimed[1].id, 6);
    mr_fifo_read_finish(&fifo, 4);

    /* Read fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, result, MR_ARRAY_SIZE(result)),
                           0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, write_limited_and_skip) {
    mr_uint8_t buf[32];
    test_elem_t src[4];
    test_elem_t elem;
    mr_uint32_t cap;
    mr_fifo_t fifo;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));
    for (i = 0; i < cap; i++) {
        elem.id = (int)i;
        mr_fifo_push(&fifo, &elem);
    }
    src[0].id = 90;
    src[1].id = 91;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, src, 2), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, cap + 8), cap);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 1), 0);
}

MR_TEST(fifo, overwrite_finish) {
    mr_uint8_t buf[32];
    test_elem_t out[2];
    test_elem_t elem;
    mr_uint32_t cap;
    mr_uint32_t ret;
    mr_fifo_t fifo;
    test_elem_t *p;
    mr_uint32_t i;

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t));
    for (i = 0; i < cap; i++) {
        elem.id = (int)i;
        mr_fifo_push(&fifo, &elem);
    }

    /* Claim overwrite space */
    ret = mr_fifo_overwrite_claim(&fifo, 0, (void **)&p, 2);
    MR_TEST_ASSERT_EQ_UINT(ret, 2);
    p[0].id = 200;
    p[1].id = 201;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), cap);

    /* Skip fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, cap - 2), cap - 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 2), 2);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 200);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 201);
}

#if defined(MR_USE_TEST_PTHREAD)
#define FIFO_MT_COUNT                   (4096)

typedef struct fifo_mt_ctx {
    volatile mr_uint32_t *__test_status;
    mr_fifo_t *fifo;
    int count;
} fifo_mt_ctx_t;

static void fifo_mt_producer_run(fifo_mt_ctx_t *ctx) {
    test_elem_t elem;
    int i;

    for (i = 0; i < ctx->count; i++) {
        elem.id = i;
        while (mr_fifo_push(ctx->fifo, &elem) != 1) {
        }
    }
}

static void *fifo_mt_producer(void *arg) {
    fifo_mt_producer_run(arg);
    return MR_NULL;
}

static void fifo_mt_consumer_run(fifo_mt_ctx_t *ctx) {
    volatile mr_uint32_t *__test_status;
    test_elem_t elem;
    int got;

    __test_status = ctx->__test_status;
    got = 0;

    while (got < ctx->count) {
        if (mr_fifo_pop(ctx->fifo, &elem) == 1) {
            MR_TEST_EXPECT_EQ_INT(elem.id, got);
            got++;
        }
    }
}

static void *fifo_mt_consumer(void *arg) {
    fifo_mt_consumer_run(arg);
    return MR_NULL;
}

MR_TEST(fifo, concurrent_spsc) {
    mr_uint8_t buf[1024];
    pthread_t producer;
    pthread_t consumer;
    fifo_mt_ctx_t ctx;
    mr_fifo_t fifo;
    int ret;

    /* Init fifo */
    MR_TEST_ASSERT_NE_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_elem_t)), 0);
    ctx.__test_status = __test_status;
    ctx.fifo = &fifo;
    ctx.count = FIFO_MT_COUNT;

    /* Start worker threads */
    ret = pthread_create(&producer, MR_NULL, fifo_mt_producer, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    ret = pthread_create(&consumer, MR_NULL, fifo_mt_consumer, &ctx);
    MR_TEST_ASSERT_EQ_INT(ret, 0);
    MR_TEST_EXPECT_EQ_INT(pthread_join(producer, MR_NULL), 0);
    MR_TEST_EXPECT_EQ_INT(pthread_join(consumer, MR_NULL), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */

/* Helpers */

typedef struct {
    int id;
} test_deep_elem_t;

MR_TEST(fifo, capacity_one_edge) {
    mr_uint8_t buf[sizeof(test_deep_elem_t)];
    test_deep_elem_t out;
    test_deep_elem_t in;
    test_deep_elem_t *p;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init fifo */
    in.id = 1;
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_size(&fifo), 1);

    /* Push fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &in), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_FALSE);
    in.id = 2;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &in), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 1);

    /* Pop fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 0);

    /* The single slot must be reusable after draining */
    in.id = 3;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &in), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 3);

    /* Claim boundaries on a one-slot fifo */
    mr_fifo_reset(&fifo);
    in.id = 4;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&p, 1), 1);
    p[0].id = 4;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&fifo, 1), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&p, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read_claim(&fifo, 0, (void **)&p, 1), 1);
    MR_TEST_ASSERT_EQ_INT(p[0].id, 4);
    mr_fifo_read_finish(&fifo, 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read_claim(&fifo, 0, (void **)&p, 1), 0);
}

MR_TEST(fifo, elemsz_one_byte_wrap) {
    mr_uint8_t buf[8];
    mr_uint8_t out[8];
    mr_uint32_t ret;
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_init(&fifo, buf, sizeof(buf), 1), 8);

    /* Write fifo data */
    ret = mr_fifo_write(&fifo, "abcdef", 6);
    MR_TEST_ASSERT_EQ_UINT(ret, 6);
    ret = mr_fifo_read(&fifo, out, 4);
    MR_TEST_ASSERT_EQ_UINT(ret, 4);
    MR_TEST_ASSERT_EQ_UINT(out[0], 'a');
    MR_TEST_ASSERT_EQ_UINT(out[1], 'b');
    MR_TEST_ASSERT_EQ_UINT(out[2], 'c');
    MR_TEST_ASSERT_EQ_UINT(out[3], 'd');
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);

    /* This write splits across the backing buffer boundary */
    ret = mr_fifo_write(&fifo, "ghijkl", 6);
    MR_TEST_ASSERT_EQ_UINT(ret, 6);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 8);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, "x", 1), 0);

    /* Peek fifo data */
    ret = mr_fifo_peek(&fifo, out, 8);
    MR_TEST_ASSERT_EQ_UINT(ret, 8);
    MR_TEST_ASSERT_EQ_UINT(out[0], 'e');
    MR_TEST_ASSERT_EQ_UINT(out[1], 'f');
    MR_TEST_ASSERT_EQ_UINT(out[2], 'g');
    MR_TEST_ASSERT_EQ_UINT(out[3], 'h');
    MR_TEST_ASSERT_EQ_UINT(out[4], 'i');
    MR_TEST_ASSERT_EQ_UINT(out[5], 'j');
    MR_TEST_ASSERT_EQ_UINT(out[6], 'k');
    MR_TEST_ASSERT_EQ_UINT(out[7], 'l');
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 8);

    /* Read fifo data */
    ret = mr_fifo_read(&fifo, out, 8);
    MR_TEST_ASSERT_EQ_UINT(ret, 8);
    MR_TEST_ASSERT_EQ_UINT(out[0], 'e');
    MR_TEST_ASSERT_EQ_UINT(out[7], 'l');
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, uninitialized_operations) {
    test_deep_elem_t sentinel;
    test_deep_elem_t out;
    test_deep_elem_t *p;
    test_deep_elem_t e;
    mr_fifo_t fifo;

    /* Init test data */
    fifo = (mr_fifo_t){0};
    e = (test_deep_elem_t){.id = 1};
    p = &sentinel;

    /* Push fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, &e, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, &out, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_peek(&fifo, &out, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite(&fifo, &e, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_size(&fifo), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_avail(&fifo), 0);

    /* A zero-capacity fifo is reported as both empty and full */
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);

    /* Claims must fail without touching the output pointer */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&p, 1), 0);
    MR_TEST_ASSERT_EQ_PTR(p, &sentinel);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read_claim(&fifo, 0, (void **)&p, 1), 0);
    MR_TEST_ASSERT_EQ_PTR(p, &sentinel);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_claim(&fifo, 0, (void **)&p, 1),
                           0);
    MR_TEST_ASSERT_EQ_PTR(p, &sentinel);

    /* Finish helpers clamp to zero capacity */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&fifo, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 1), 0);
    mr_fifo_read_finish(&fifo, 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);
}

MR_TEST(fifo, reinit_and_failed_reinit) {
    test_deep_elem_t out;
    mr_uint8_t buf1[16];
    mr_uint8_t buf2[16];
    test_deep_elem_t e1;
    test_deep_elem_t e2;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init test data */
    e1 = (test_deep_elem_t){.id = 1};
    e2 = (test_deep_elem_t){.id = 2};

    /* Init fifo */
    cap = mr_fifo_init(&fifo, buf1, sizeof(buf1), sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 16 / sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e1), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e2), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);

    /* Re-init resets the cursors and binds the new buffer */
    cap = mr_fifo_init(&fifo, buf2, sizeof(buf2), sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 16 / sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, buf2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e1), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 1);

    /* A failed re-init must keep the fifo intact and usable */
    cap = mr_fifo_init(&fifo, buf2, 2, sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, buf2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e2), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 2);
}

MR_TEST(fifo, elemsz_truncation_sentinel) {
    test_deep_elem_t out;
    mr_uint8_t buf[10];
    test_deep_elem_t e;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    e = (test_deep_elem_t){.id = 1};

    /* Init fifo */
    buf[8] = 0xAA;
    buf[9] = 0x55;
    cap = mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 2);

    /* Push fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    e.id = 2;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
    e.id = 3;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 0);

    /* Pop fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 1);
    e.id = 3;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 3);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);

    /* Unused bytes beyond capacity * elemsz must be untouched */
    MR_TEST_EXPECT_EQ_UINT(buf[8], 0xAA);
    MR_TEST_EXPECT_EQ_UINT(buf[9], 0x55);
}

MR_TEST(fifo, write_split_wrap_elemsz) {
    mr_uint8_t buf[3 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out[3];
    test_deep_elem_t in[3];
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 3);
    in[0].id = 1;
    in[1].id = 2;
    in[2].id = 3;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, in, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 1), 1);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 1);

    /* Only two of three fit, the second element wraps to the buffer start */
    in[0].id = 3;
    in[1].id = 4;
    in[2].id = 5;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, in, 3), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 3);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 3), 3);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 2);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 3);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 4);
}

MR_TEST(fifo, overwrite_last_elements) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t src[5];
    test_deep_elem_t out[4];
    test_deep_elem_t e;
    mr_uint32_t ret;
    mr_fifo_t fifo;
    mr_uint32_t i;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    for (i = 0; i < 4; i++) {
        e.id = (int)i;
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    }

    /* Overwrite fifo data */
    src[0].id = 10;
    src[1].id = 11;
    src[2].id = 12;
    src[3].id = 13;
    src[4].id = 14;
    ret = mr_fifo_overwrite(&fifo, src, 5);
    MR_TEST_ASSERT_EQ_UINT(ret, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 4), 4);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 11);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 12);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 13);
    MR_TEST_ASSERT_EQ_INT(out[3].id, 14);

    src[0].id = 20;
    src[1].id = 21;
    src[2].id = 22;
    src[3].id = 23;
    src[4].id = 24;
    ret = mr_fifo_overwrite(&fifo, src, 5);
    MR_TEST_ASSERT_EQ_UINT(ret, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 4), 4);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 21);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 22);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 23);
    MR_TEST_ASSERT_EQ_INT(out[3].id, 24);
}

MR_TEST(fifo, overwrite_zero_and_empty) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t src[2];
    test_deep_elem_t out[2];
    test_deep_elem_t e;
    mr_fifo_t fifo;
    mr_uint32_t i;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    src[0].id = 1;
    src[1].id = 2;

    /* Overwrite fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite(&fifo, src, 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);

    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite(&fifo, src, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 2), 2);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 1);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 2);

    /* Fill fifo */
    for (i = 0; i < 4; i++) {
        e.id = (int)i;
        mr_fifo_push(&fifo, &e);
    }
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite(&fifo, src, 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
}

MR_TEST(fifo, claim_offset_boundaries) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out[4];
    test_deep_elem_t in;
    test_deep_elem_t *p;
    mr_uint32_t ret;
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    in.id = 1;
    mr_fifo_push(&fifo, &in);
    in.id = 2;
    mr_fifo_push(&fifo, &in);
    in.id = 3;
    mr_fifo_push(&fifo, &in);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 1), 1);

    /* Free space spans the wrap, each claim returns one contiguous run */
    ret = mr_fifo_write_claim(&fifo, 0, (void **)&p, 2);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    p[0].id = 4;
    ret = mr_fifo_write_claim(&fifo, 1, (void **)&p, 2);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    p[0].id = 5;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&fifo, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 4), 4);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 2);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 3);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 4);
    MR_TEST_ASSERT_EQ_INT(out[3].id, 5);

    /* Offset at the availability boundary gets rejected */
    in.id = 6;
    mr_fifo_push(&fifo, &in);
    in.id = 7;
    mr_fifo_push(&fifo, &in);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 2, (void **)&p, 1), 0);
    ret = mr_fifo_write_claim(&fifo, 0, (void **)&p, 1);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    p[0].id = 8;
    ret = mr_fifo_write_claim(&fifo, 1, (void **)&p, 1);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    p[0].id = 9;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&fifo, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 4), 4);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 6);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 7);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 8);
    MR_TEST_ASSERT_EQ_INT(out[3].id, 9);
}

MR_TEST(fifo, claim_finish_clamping) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t *p;
    test_deep_elem_t e;
    mr_uint32_t ret;
    mr_fifo_t fifo;

    e = (test_deep_elem_t){.id = 1};

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);

    /* Finishing more than avail clamps instead of corrupting the cursor */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&p, 3), 3);
    ret = mr_fifo_write_finish(&fifo, 10);
    MR_TEST_ASSERT_EQ_UINT(ret, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_full(&fifo), MR_TRUE);
    mr_fifo_reset(&fifo);

    /* Read finish clamps to the fifo length */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    e.id = 2;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    ret = mr_fifo_read_claim(&fifo, 0, (void **)&p, 2);
    MR_TEST_ASSERT_EQ_UINT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(p[0].id, 1);
    mr_fifo_read_finish(&fifo, 99);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    mr_fifo_reset(&fifo);

    /* Overwrite finish clamps to the fifo capacity */
    ret = mr_fifo_overwrite_finish(&fifo, 99);
    MR_TEST_ASSERT_EQ_UINT(ret, 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
}

MR_TEST(fifo, overwrite_claim_wrap_protocol) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out[4];
    test_deep_elem_t in[3];
    test_deep_elem_t *p;
    mr_uint32_t ret;
    mr_fifo_t fifo;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    in[0].id = 1;
    in[1].id = 2;
    in[2].id = 3;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, in, 3), 3);

    /* Only one free slot, the claim is limited by contiguity */
    ret = mr_fifo_overwrite_claim(&fifo, 0, (void **)&p, 2);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    p[0].id = 4;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 1), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);

    /* Offset claim overwrites unread data and spans the wrap */
    ret = mr_fifo_overwrite_claim(&fifo, 1, (void **)&p, 3);
    MR_TEST_ASSERT_EQ_UINT(ret, 3);
    p[0].id = 5;
    p[1].id = 6;
    p[2].id = 7;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 4), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 4), 4);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 1);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 5);
    MR_TEST_ASSERT_EQ_INT(out[2].id, 6);
    MR_TEST_ASSERT_EQ_INT(out[3].id, 7);

    /* Offset at the capacity boundary gets rejected */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_claim(&fifo, 4, (void **)&p, 1),
                           0);
}

MR_TEST(fifo, overwrite_finish_after_drain) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out[2];
    test_deep_elem_t *p;
    test_deep_elem_t e;
    mr_fifo_t fifo;

    /* Init test data */
    e = (test_deep_elem_t){.id = 1};

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    e.id = 2;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out[0]), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out[1]), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);

    /* Claim overwrite space */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_claim(&fifo, 0, (void **)&p, 2),
                           2);
    p[0].id = 3;
    p[1].id = 4;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 2), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 2), 2);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 3);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 4);
}

MR_TEST(fifo, peek_partial_no_advance) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out[2];
    test_deep_elem_t one;
    test_deep_elem_t e;
    mr_uint32_t ret;
    mr_fifo_t fifo;

    e = (test_deep_elem_t){.id = 1};

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    e.id = 2;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);

    /* Peek fifo data */
    ret = mr_fifo_peek(&fifo, &one, 1);
    MR_TEST_ASSERT_EQ_UINT(ret, 1);
    MR_TEST_ASSERT_EQ_INT(one.id, 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);

    /* Peeking more than available clamps to the length */
    ret = mr_fifo_peek(&fifo, out, 5);
    MR_TEST_ASSERT_EQ_UINT(ret, 2);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 1);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 2);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);

    /* Peek fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_peek(&fifo, out, 0), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 2);

    /* Read fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, out, 2), 2);
    MR_TEST_ASSERT_EQ_INT(out[0].id, 1);
    MR_TEST_ASSERT_EQ_INT(out[1].id, 2);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
}

MR_TEST(fifo, skip_clamp_partial) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out;
    test_deep_elem_t e;
    mr_fifo_t fifo;
    mr_uint32_t i;

    e = (test_deep_elem_t){.id = 1};

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);
    for (i = 0; i < 4; i++) {
        e.id = (int)i;
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    }

    /* Skip fifo data */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 3), 3);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 1);

    /* Skipping more than available clamps to the length */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 5), 1);
    MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 1), 0);

    /* Push fifo data */
    e.id = 5;
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 5);
}

#if defined(MR_USE_MALLOC)
MR_TEST(fifo, ops_after_free) {
    test_deep_elem_t sentinel;
    test_deep_elem_t out;
    test_deep_elem_t *p;
    test_deep_elem_t e;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init test data */
    fifo = (mr_fifo_t){0};
    e = (test_deep_elem_t){.id = 1};
    p = &sentinel;

    /* Allocate fifo */
    cap = mr_fifo_alloc(&fifo, 4, sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 4);
    mr_fifo_free(&fifo);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_size(&fifo), 4);

    /* Finish fifo read */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write(&fifo, &e, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_read(&fifo, &out, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_peek(&fifo, &out, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_overwrite(&fifo, &e, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_skip(&fifo, 1), 0);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_claim(&fifo, 0, (void **)&p, 1), 0);
    MR_TEST_ASSERT_EQ_PTR(p, &sentinel);
    mr_fifo_read_finish(&fifo, 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), 0);

    /* Finish helpers on an uninitialized fifo must be no-ops */
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_write_finish(&fifo, 1), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_len(&fifo), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_overwrite_finish(&fifo, 1), 0);
    MR_TEST_EXPECT_EQ_UINT(mr_fifo_len(&fifo), 0);

    /* Reset fifo */
    mr_fifo_reset(&fifo);

    /* A double free must be a no-op */
    mr_fifo_free(&fifo);
    MR_TEST_EXPECT_EQ_PTR(fifo.buf, MR_NULL);
}
#endif /* defined(MR_USE_MALLOC) */

#if defined(MR_USE_MALLOC)
MR_TEST(fifo, alloc_edge_numbers) {
    test_deep_elem_t out;
    test_deep_elem_t e;
    mr_uint32_t cap;
    mr_fifo_t fifo;

    /* Init test data */
    fifo = (mr_fifo_t){0};
    e = (test_deep_elem_t){.id = 1};

    /* Zero elements allocates nothing */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_alloc(&fifo, 0, sizeof(test_deep_elem_t)),
                           0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    /* Beyond the internal capacity limit */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_alloc(&fifo, (MR_UINT32_MAX / 2U) + 2U, 1),
                           0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    /* Element number times element size would overflow */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_alloc(&fifo, 2, (MR_UINT32_MAX / 2U) + 1U),
                           0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    /* A single maximum sized element cannot be allocated */
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_alloc(&fifo, 1, MR_UINT32_MAX), 0);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);

    /* Allocation still works after the failures */
    cap = mr_fifo_alloc(&fifo, 3, sizeof(test_deep_elem_t));
    MR_TEST_ASSERT_EQ_UINT(cap, 3);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
    MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
    MR_TEST_ASSERT_EQ_INT(out.id, 1);
    mr_fifo_free(&fifo);
    MR_TEST_ASSERT_EQ_PTR(fifo.buf, MR_NULL);
}
#endif /* defined(MR_USE_MALLOC) */

MR_TEST(fifo, long_run_cursor_stability) {
    mr_uint8_t buf[4 * sizeof(test_deep_elem_t)];
    test_deep_elem_t out;
    test_deep_elem_t e;
    mr_fifo_t fifo;
    mr_uint32_t r;
    mr_uint32_t i;
    int pushed;
    int popped;

    /* Prepare test data */
    pushed = 0;
    popped = 0;

    /* Init fifo */
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&fifo, buf, sizeof(buf), sizeof(test_deep_elem_t)), 4);

    /* Fill fifo */
    for (r = 0; r < 3; r++) {
        for (i = 0; i < 3; i++) {
            e.id = pushed++;
            MR_TEST_ASSERT_EQ_UINT(mr_fifo_push(&fifo, &e), 1);
            MR_TEST_ASSERT_EQ_UINT(mr_fifo_len(&fifo), i + 1);
        }
        for (i = 0; i < 3; i++) {
            MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&fifo, &out), 1);
            MR_TEST_ASSERT_EQ_INT(out.id, popped++);
        }
        MR_TEST_ASSERT_EQ_INT(mr_fifo_is_empty(&fifo), MR_TRUE);
        MR_TEST_ASSERT_EQ_UINT(mr_fifo_avail(&fifo), 4);
    }
}

#if defined(MR_USE_TEST_PTHREAD)
/* Multi-thread test thread count definition */
#define MT_THREADS                      (4)

/* Multi-thread test iteration count definition */
#define MT_ITERS                        (200)

/* Multi-thread test per-push retry limit definition */
#define MT_PUSH_RETRY                   (1000)

/* Multi-thread test spin safety limit definition */
#define MT_SPIN_LIMIT                   (2000000)

/* Fifo test tag encoding definition */
#define MT_FIFO_TAG(_pid, _seq)                                                \
    (((mr_uint32_t)(_pid) << 16) | (mr_uint32_t)(_seq))

/* Fifo test tag slot number definition */
#define MT_FIFO_SLOTS                   (MT_THREADS * MT_ITERS)

/* Multi-thread fifo context type */
typedef struct mt_fifo_ctx {
    mr_fifo_t fifo;
    mr_spinlock_t producer_lock;
    mr_spinlock_t consumer_lock;
    mr_atomic_t pushed;
    mr_atomic_t finished;
    mr_atomic_t popped;
    mr_atomic_t invalid;
    mr_atomic_t start;
    mr_atomic_t producers_done;
    mr_uint8_t seen[MT_FIFO_SLOTS];
    int producers;
} mt_fifo_ctx_t;

/* Multi-thread fifo worker argument type */
typedef struct mt_fifo_arg {
    mt_fifo_ctx_t *ctx;
    int id;
} mt_fifo_arg_t;

static void *mt_fifo_producer(void *argument) {
    mr_uint32_t tag;
    mt_fifo_arg_t *arg;
    mt_fifo_ctx_t *ctx;
    mr_uint32_t pushed;
    int i, retry;
    int pid;

    arg = argument;
    ctx = arg->ctx;
    pid = arg->id;

    while (mr_atomic_load(&ctx->start) == 0) {
    }

    for (i = 0; i < MT_ITERS; i++) {
        tag = MT_FIFO_TAG(pid, i);
        retry = 0;
        pushed = 0;
        while ((pushed == 0) && (retry < MT_PUSH_RETRY)) {
            mr_spinlock_lock(&ctx->producer_lock);
            pushed = mr_fifo_push(&ctx->fifo, &tag);
            mr_spinlock_unlock(&ctx->producer_lock);
            retry++;
        }
        if (pushed != 0) {
            mr_atomic_fetch_add(&ctx->pushed, 1);
        }
    }
    mr_atomic_fetch_add(&ctx->producers_done, 1);
    return MR_NULL;
}

static void mt_fifo_record(mt_fifo_ctx_t *ctx, mr_uint32_t tag) {
    mr_uint32_t producer;
    mr_uint32_t sequence;
    mr_uint32_t index;

    producer = tag >> 16;
    sequence = tag & 0xffffU;

    mr_atomic_fetch_add(&ctx->popped, 1);
    if ((producer >= MT_THREADS) || (sequence >= MT_ITERS)) {
        mr_atomic_fetch_add(&ctx->invalid, 1);
        return;
    }

    index = (producer * MT_ITERS) + sequence;
    if (ctx->seen[index] != 0) {
        ctx->seen[index] = 2;
    } else {
        ctx->seen[index] = 1;
    }
}

static void *mt_fifo_consumer(void *argument) {
    mt_fifo_ctx_t *ctx;
    mr_uint32_t popped;
    mr_uint32_t tag;
    mr_bool_t done;
    int spins;

    ctx = argument;
    spins = 0;

    while (mr_atomic_load(&ctx->start) == 0) {
    }

    while (spins < MT_SPIN_LIMIT) {
        mr_spinlock_lock(&ctx->consumer_lock);
        popped = mr_fifo_pop(&ctx->fifo, &tag);
        done = (mr_atomic_load(&ctx->producers_done) == ctx->producers)
            && mr_fifo_is_empty(&ctx->fifo);
        if (popped != 0) {
            mt_fifo_record(ctx, tag);
        }
        mr_spinlock_unlock(&ctx->consumer_lock);
        if (popped != 0) {
            spins = 0;
            continue;
        }
        if (done) {
            break;
        }
        spins++;
    }
    return MR_NULL;
}

static int mt_fifo_dup_count(mt_fifo_ctx_t *ctx) {
    mr_uint32_t i;
    int dups;

    dups = 0;

    for (i = 0; i < MT_FIFO_SLOTS; i++) {
        if (ctx->seen[i] == 2) {
            dups++;
        }
    }
    return dups;
}

static void mt_fifo_check_conservation(volatile mr_uint32_t *__test_status,
                                       mt_fifo_ctx_t *ctx) {
    MR_TEST_EXPECT_EQ_UINT(mr_atomic_load(&ctx->popped),
                           mr_atomic_load(&ctx->pushed));
    MR_TEST_EXPECT_EQ_UINT(mr_atomic_load(&ctx->invalid), 0);
    MR_TEST_EXPECT_EQ_INT(mt_fifo_dup_count(ctx), 0);
}

static void mt_fifo_check_ring(volatile mr_uint32_t *__test_status,
                               int producers, int consumers) {
    mr_uint8_t buf[16 * sizeof(mr_uint32_t)];
    pthread_t producer_threads[MT_THREADS];
    mt_fifo_arg_t args[MT_THREADS];
    pthread_t consumer_threads[2];
    int started_producers;
    int started_consumers;
    mt_fifo_ctx_t ctx;
    int i, ret;

    started_producers = 0;
    started_consumers = 0;

    mr_memset(&ctx, 0, sizeof(ctx));
    mr_spinlock_init(&ctx.producer_lock);
    mr_spinlock_init(&ctx.consumer_lock);
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&ctx.fifo, buf, sizeof(buf), sizeof(mr_uint32_t)), 16);

    for (i = 0; i < producers; i++) {
        args[i].id = i;
        args[i].ctx = &ctx;
        ret = pthread_create(&producer_threads[i], MR_NULL, mt_fifo_producer,
                             &args[i]);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        started_producers++;
    }
    ctx.producers = started_producers;
    for (i = 0; i < consumers; i++) {
        ret = pthread_create(&consumer_threads[i], MR_NULL, mt_fifo_consumer,
                             &ctx);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        started_consumers++;
    }
    mr_atomic_store(&ctx.start, 1);
    for (i = 0; i < started_producers; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(producer_threads[i], MR_NULL), 0);
    }
    for (i = 0; i < started_consumers; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(consumer_threads[i], MR_NULL), 0);
    }

    /* Every successfully pushed element must be popped exactly once */
    MR_TEST_EXPECT_GT_UINT(mr_atomic_load(&ctx.pushed), 0);
    mt_fifo_check_conservation(__test_status, &ctx);
}

MR_TEST(fifo, mt_mpsc_push) {
    /* Check concurrent fifo ring */
    mt_fifo_check_ring(__test_status, MT_THREADS, 1);
}

MR_TEST(fifo, mt_mpmc_ring) {
    /* Check concurrent fifo ring */
    mt_fifo_check_ring(__test_status, 2, 2);
}

MR_TEST(fifo, mt_spmc_pop) {
    mr_uint8_t buf[32 * sizeof(mr_uint32_t)];
    pthread_t threads[MT_THREADS];
    mt_fifo_ctx_t ctx;
    mr_uint32_t tag;
    int created;
    int i, ret;

    created = 0;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    mr_spinlock_init(&ctx.producer_lock);
    mr_spinlock_init(&ctx.consumer_lock);
    ctx.producers = 1;
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&ctx.fifo, buf, sizeof(buf), sizeof(mr_uint32_t)), 32);

    /* Start serialized consumers before filling the bounded fifo */
    for (i = 0; i < MT_THREADS; i++) {
        ret = pthread_create(&threads[i], MR_NULL, mt_fifo_consumer, &ctx);
        MR_TEST_EXPECT_EQ_INT(ret, 0);
        if (ret != 0) {
            break;
        }
        created++;
    }
    if (created == 0) {
        return;
    }
    mr_atomic_store(&ctx.start, 1);

    /* Single producer pushes a known set of tags */
    for (i = 0; i < MT_ITERS; i++) {
        tag = MT_FIFO_TAG(0, i);
        while (mr_fifo_push(&ctx.fifo, &tag) == 0) {
        }
        mr_atomic_fetch_add(&ctx.pushed, 1);
    }
    mr_atomic_store(&ctx.producers_done, 1);

    /* Join worker threads */
    for (i = 0; i < created; i++) {
        MR_TEST_EXPECT_EQ_INT(pthread_join(threads[i], MR_NULL), 0);
    }

    /* Multiple consumers popping one fifo must drain it exactly once */
    mt_fifo_check_conservation(__test_status, &ctx);
}

MR_TEST(fifo, claim_serialized_publish) {
    mr_uint32_t buf[16];
    mt_fifo_ctx_t ctx;
    mr_uint32_t *slot;
    mr_uint32_t tag;
    int producer, i;

    /* Init test data */
    mr_memset(&ctx, 0, sizeof(ctx));
    MR_TEST_ASSERT_EQ_UINT(
        mr_fifo_init(&ctx.fifo, buf, sizeof(buf), sizeof(mr_uint32_t)), 16);

    /* Drain fifo */
    for (i = 0; i < MT_ITERS; i++) {
        for (producer = 0; producer < 2; producer++) {
            tag = MT_FIFO_TAG(producer, i);
            MR_TEST_ASSERT_EQ_UINT(
                mr_fifo_write_claim(&ctx.fifo, 0, (void **)&slot, 1), 1);
            *slot = tag;
            MR_TEST_ASSERT_EQ_UINT(mr_fifo_write_finish(&ctx.fifo, 1), 1);
            mr_atomic_fetch_add(&ctx.finished, 1);

            MR_TEST_ASSERT_EQ_UINT(mr_fifo_pop(&ctx.fifo, &tag), 1);
            mt_fifo_record(&ctx, tag);
        }
    }

    /* Load atomic value */
    MR_TEST_EXPECT_EQ_UINT(mr_atomic_load(&ctx.popped),
                           mr_atomic_load(&ctx.finished));
    MR_TEST_EXPECT_EQ_UINT(mr_atomic_load(&ctx.invalid), 0);
    MR_TEST_EXPECT_EQ_INT(mt_fifo_dup_count(&ctx), 0);
    MR_TEST_EXPECT_EQ_INT(mr_fifo_is_empty(&ctx.fifo), MR_TRUE);
}
#endif /* defined(MR_USE_TEST_PTHREAD) */
#endif /* defined(MR_USE_TEST) */
