/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/kernel/mr_list_array.h>

/* Helpers */

typedef struct test_node {
    mr_list_t link;
    int id;
} test_node_t;

MR_TEST(list, static_init) {
    static mr_list_t head = MR_LIST_INIT(&head);

    /* Check empty list is */
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_TRUE);
    MR_TEST_ASSERT_EQ_PTR(head.next, &head);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &head);
}

MR_TEST(list, init_empty) {
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_TRUE);
}

MR_TEST(list, add) {
    test_node_t n1, n2, n3;
    int ids[3] = {0};
    test_node_t *n;
    mr_list_t *pos;
    mr_list_t head;
    int idx;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    n3.id = 3;
    mr_list_add(&head, &n1.link);
    mr_list_add(&head, &n2.link);
    mr_list_add(&head, &n3.link);

    /* Check list insertion */
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        MR_TEST_ASSERT_LT_INT(idx, 3);
        n = MR_LIST_ENTRY(pos, test_node_t, link);
        ids[idx++] = n->id;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);
    MR_TEST_ASSERT_EQ_INT(ids[0], 1);
    MR_TEST_ASSERT_EQ_INT(ids[1], 2);
    MR_TEST_ASSERT_EQ_INT(ids[2], 3);
}

MR_TEST(list, insert) {
    test_node_t n1, n2;
    test_node_t *n;
    mr_list_t head;
    mr_list_t *pos;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    mr_list_insert(&head, &n1.link);
    mr_list_insert(&head, &n2.link);

    /* Check list insertion */
    pos = head.next;
    n = MR_LIST_ENTRY(pos, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 2);
    pos = pos->next;
    n = MR_LIST_ENTRY(pos, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 1);
}

MR_TEST(list, del) {
    test_node_t n1, n2;
    test_node_t *n;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    mr_list_add(&head, &n1.link);
    mr_list_add(&head, &n2.link);

    /* Delete list node */
    mr_list_del(&n1.link);
    n = MR_LIST_ENTRY(head.next, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), 0);
    MR_TEST_ASSERT_EQ_INT(n->id, 2);
}

MR_TEST(list, replace) {
    test_node_t n1, n2, n3;
    test_node_t *n;
    mr_list_t head;
    mr_list_t *pos;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    n3.id = 3;
    mr_list_add(&head, &n1.link);
    mr_list_add(&head, &n2.link);

    /* Replace list node */
    mr_list_replace(&n3.link, &n1.link);

    /* Check node replacement */
    pos = head.next;
    n = MR_LIST_ENTRY(pos, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 3);
    pos = pos->next;
    n = MR_LIST_ENTRY(pos, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 2);
}

MR_TEST(list, move) {
    mr_list_t head1, head2;
    test_node_t n1;
    test_node_t *n;

    /* Init list */
    mr_list_init(&head1);
    mr_list_init(&head2);
    n1.id = 42;
    mr_list_add(&head1, &n1.link);

    /* Move list node */
    mr_list_move(&n1.link, &head2);
    n = MR_LIST_ENTRY(head2.next, test_node_t, link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head1), 1);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head2), 0);
    MR_TEST_ASSERT_EQ_INT(n->id, 42);
}

MR_TEST(list, safe_foreach_del) {
    test_node_t nodes[4];
    mr_list_t *pos, *l;
    test_node_t *node;
    int ids[2] = {0};
    mr_list_t head;
    test_node_t *n;
    int i, idx;

    /* Init list */
    mr_list_init(&head);
    for (i = 0; i < 4; ++i) {
        nodes[i].id = i;
        mr_list_add(&head, &nodes[i].link);
    }

    /* Delete list node */
    MR_LIST_FOR_EACH_SAFE(pos, l, &head) {
        node = MR_LIST_ENTRY(pos, test_node_t, link);
        if ((node->id % 2) == 0) {
            mr_list_del(pos);
        }
    }

    /* Delete during safe iteration */
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        MR_TEST_ASSERT_LT_INT(idx, 2);
        n = MR_LIST_ENTRY(pos, test_node_t, link);
        ids[idx++] = n->id;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 2);
    MR_TEST_ASSERT_EQ_INT(ids[0], 1);
    MR_TEST_ASSERT_EQ_INT(ids[1], 3);
}

MR_TEST(list, single_entry_lifecycle) {
    test_node_t node;
    mr_list_t other;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    mr_list_init(&other);
    node.id = 7;

    /* Add list */
    mr_list_add(&head, &node.link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(head.next, &node.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &node.link);

    /* Delete list node */
    mr_list_del(&node.link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_TRUE);
    MR_TEST_ASSERT_EQ_PTR(node.link.next, &node.link);
    MR_TEST_ASSERT_EQ_PTR(node.link.prev, &node.link);

    /* Move list node */
    mr_list_move(&node.link, &other);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&other), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(other.next, &node.link);
    mr_list_del(&node.link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&other), MR_TRUE);
}

MR_TEST(list, replace_single_entry) {
    test_node_t old_node;
    test_node_t new_node;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    old_node.id = 1;
    new_node.id = 2;
    mr_list_add(&head, &old_node.link);
    mr_list_replace(&new_node.link, &old_node.link);

    /* Delete list node */
    MR_TEST_ASSERT_EQ_PTR(head.next, &new_node.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &new_node.link);
    MR_TEST_ASSERT_EQ_PTR(old_node.link.next, &old_node.link);
    MR_TEST_ASSERT_EQ_PTR(old_node.link.prev, &old_node.link);
    mr_list_del(&new_node.link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_TRUE);
}

MR_TEST(list, array_init) {
    mr_list_t lists[4] = MR_LISTS_INIT(lists, 4);
    mr_size_t i;

    /* Check array init */
    for (i = 0; i < MR_ARRAY_SIZE(lists); i++) {
        MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&lists[i]), MR_TRUE);
        MR_TEST_ASSERT_EQ_PTR(lists[i].next, &lists[i]);
        MR_TEST_ASSERT_EQ_PTR(lists[i].prev, &lists[i]);
    }
}

MR_TEST(list, add_insert_order) {
    test_node_t n1, n2, n3;
    test_node_t *n;
    mr_list_t head;
    mr_list_t *pos;
    int ids[3] = {0};
    int idx;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    n3.id = 3;
    mr_list_add(&head, &n1.link);
    mr_list_insert(&head, &n2.link);
    mr_list_add(&head, &n3.link);

    /* Check insertion order */
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        MR_TEST_ASSERT_LT_INT(idx, 3);
        n = MR_LIST_ENTRY(pos, test_node_t, link);
        ids[idx++] = n->id;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);
    MR_TEST_ASSERT_EQ_INT(ids[0], 2);
    MR_TEST_ASSERT_EQ_INT(ids[1], 1);
    MR_TEST_ASSERT_EQ_INT(ids[2], 3);
}

MR_TEST(list, empty_foreach) {
    mr_list_t head;
    mr_list_t *pos;
    int count;

    /* Init list */
    mr_list_init(&head);
    count = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        count++;
    }
    MR_TEST_ASSERT_EQ_INT(count, 0);
}

/* Helpers */

typedef struct test_deep_node {
    mr_list_t link;
    int id;
} test_deep_node_t;

typedef struct test_link_first {
    mr_list_t link;
    int id;
} test_link_first_t;

typedef struct test_link_last {
    int id;
    mr_list_t link;
} test_link_last_t;

MR_TEST(list, links_integrity_add) {
    test_deep_node_t n1;
    test_deep_node_t n2;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;
    mr_list_add(&head, &n1.link);
    mr_list_add(&head, &n2.link);

    /* Check empty list is */
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(head.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &head);
    MR_TEST_ASSERT_EQ_PTR(n2.link.next, &head);
    MR_TEST_ASSERT_EQ_PTR(n2.link.prev, &n1.link);
}

MR_TEST(list, links_integrity_insert) {
    test_deep_node_t n1;
    test_deep_node_t n2;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    n1.id = 1;
    n2.id = 2;

    /* Insert list node */
    mr_list_insert(&head, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &head);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &head);

    mr_list_insert(&head, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(head.next, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.prev, &head);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &head);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &n2.link);
}

MR_TEST(list, backward_traverse) {
    test_deep_node_t nodes[3];
    test_deep_node_t *n;
    mr_list_t head;
    mr_list_t *pos;
    int ids[3] = {0};
    int idx;

    /* Init list */
    mr_list_init(&head);
    for (idx = 0; idx < 3; idx++) {
        nodes[idx].id = idx + 1;
        mr_list_add(&head, &nodes[idx].link);
    }

    /* Traverse list backwards */
    MR_TEST_ASSERT_EQ_PTR(head.prev, &nodes[2].link);
    idx = 0;
    for (pos = head.prev; pos != &head; pos = pos->prev) {
        MR_TEST_ASSERT_LT_INT(idx, 3);
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        ids[idx++] = n->id;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);
    MR_TEST_ASSERT_EQ_INT(ids[0], 3);
    MR_TEST_ASSERT_EQ_INT(ids[1], 2);
    MR_TEST_ASSERT_EQ_INT(ids[2], 1);
}

MR_TEST(list, del_middle_relinks) {
    test_deep_node_t nodes[3];
    test_deep_node_t *n;
    mr_list_t head;
    mr_list_t *pos;
    int idx;

    /* Init list */
    mr_list_init(&head);
    for (idx = 0; idx < 3; idx++) {
        nodes[idx].id = idx + 1;
        mr_list_add(&head, &nodes[idx].link);
    }

    /* Delete list node */
    mr_list_del(&nodes[1].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[0].link.next, &nodes[2].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[2].link.prev, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(head.next, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &nodes[2].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[1].link.next, &nodes[1].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[1].link.prev, &nodes[1].link);

    /* Check middle node removal */
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        MR_TEST_ASSERT_EQ_INT(n->id, idx == 0 ? 1 : 3);
        idx++;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 2);
}

MR_TEST(list, del_idempotent_self_linked) {
    test_deep_node_t n1;
    test_deep_node_t n2;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    mr_list_init(&n1.link);
    n1.id = 1;
    n2.id = 2;

    /* Delete of a node that was never added keeps it self linked */
    mr_list_del(&n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &n1.link);

    /* Add list */
    mr_list_add(&head, &n1.link);
    mr_list_add(&head, &n2.link);
    mr_list_del(&n1.link);
    mr_list_del(&n1.link);

    /* Check empty list is */
    MR_TEST_ASSERT_EQ_PTR(head.next, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.prev, &head);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &n1.link);
}

MR_TEST(list, move_within_same_list) {
    test_deep_node_t nodes[3];
    test_deep_node_t *n;
    mr_list_t head;
    mr_list_t *pos;
    int idx;

    /* Init list */
    mr_list_init(&head);
    for (idx = 0; idx < 3; idx++) {
        nodes[idx].id = idx + 1;
        mr_list_add(&head, &nodes[idx].link);
    }

    /* Move the head entry to the tail */
    mr_list_move(&nodes[0].link, &head);
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        MR_TEST_ASSERT_EQ_INT(n->id, idx == 0 ? 2 : (idx == 1 ? 3 : 1));
        idx++;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);

    /* Moving the tail entry keeps the order unchanged */
    mr_list_move(&nodes[0].link, &head);
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        MR_TEST_ASSERT_EQ_INT(n->id, idx == 0 ? 2 : (idx == 1 ? 3 : 1));
        idx++;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);

    /* Move the middle entry to the tail */
    mr_list_move(&nodes[2].link, &head);
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        MR_TEST_ASSERT_EQ_INT(n->id, idx == 0 ? 2 : (idx == 1 ? 1 : 3));
        idx++;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 3);
}

MR_TEST(list, move_single_element_same_list) {
    test_deep_node_t n1;
    mr_list_t head;

    /* Init list */
    mr_list_init(&head);
    n1.id = 42;
    mr_list_add(&head, &n1.link);

    /* Move list node */
    mr_list_move(&n1.link, &head);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(head.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &head);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &head);
}

MR_TEST(list, replace_head_and_tail) {
    test_deep_node_t nodes[3];
    test_deep_node_t n4;
    test_deep_node_t n5;
    test_deep_node_t *n;
    mr_list_t head;
    mr_list_t *pos;

    /* Init list */
    mr_list_init(&head);
    nodes[0].id = 1;
    nodes[1].id = 2;
    nodes[2].id = 3;
    mr_list_add(&head, &nodes[0].link);
    mr_list_add(&head, &nodes[1].link);
    mr_list_add(&head, &nodes[2].link);
    n4.id = 4;
    n5.id = 5;

    /* Replace the head entry */
    mr_list_replace(&n4.link, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(head.next, &n4.link);
    MR_TEST_ASSERT_EQ_PTR(n4.link.prev, &head);
    MR_TEST_ASSERT_EQ_PTR(n4.link.next, &nodes[1].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[1].link.prev, &n4.link);
    MR_TEST_ASSERT_EQ_PTR(nodes[0].link.next, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[0].link.prev, &nodes[0].link);

    /* Replace the tail entry */
    mr_list_replace(&n5.link, &nodes[2].link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &n5.link);
    MR_TEST_ASSERT_EQ_PTR(n5.link.next, &head);
    MR_TEST_ASSERT_EQ_PTR(n5.link.prev, &nodes[1].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[1].link.next, &n5.link);
    MR_TEST_ASSERT_EQ_PTR(nodes[2].link.next, &nodes[2].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[2].link.prev, &nodes[2].link);

    /* Forward iteration sees the new entries in place */
    pos = head.next;
    n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 4);
    pos = pos->next;
    n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 2);
    pos = pos->next;
    n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
    MR_TEST_ASSERT_EQ_INT(n->id, 5);
    MR_TEST_ASSERT_EQ_PTR(pos->next, &head);
}

MR_TEST(list, safe_foreach_empty_and_delete_all) {
    test_deep_node_t nodes[3];
    mr_list_t head;
    mr_list_t *pos;
    mr_list_t *l;
    int count;

    /* Init list */
    mr_list_init(&head);
    count = 0;
    MR_LIST_FOR_EACH_SAFE(pos, l, &head) {
        count++;
    }
    MR_TEST_ASSERT_EQ_INT(count, 0);

    /* Check safe list iteration */
    for (count = 0; count < 3; count++) {
        nodes[count].id = count;
        mr_list_add(&head, &nodes[count].link);
    }
    MR_LIST_FOR_EACH_SAFE(pos, l, &head) {
        mr_list_del(pos);
    }
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head), MR_TRUE);
    MR_TEST_ASSERT_EQ_PTR(head.next, &head);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &head);
    MR_TEST_ASSERT_EQ_PTR(nodes[0].link.next, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[2].link.prev, &nodes[2].link);
}

MR_TEST(list, entry_macro_member_positions) {
    test_link_first_t first;
    test_link_last_t last;
    test_link_first_t *ef;
    test_link_last_t *el;

    /* Check entry member offsets */
    first.id = 1;
    last.id = 2;
    ef = MR_LIST_ENTRY(&first.link, test_link_first_t, link);
    el = MR_LIST_ENTRY(&last.link, test_link_last_t, link);
    MR_TEST_ASSERT_EQ_PTR(ef, &first);
    MR_TEST_ASSERT_EQ_PTR(el, &last);
    MR_TEST_ASSERT_EQ_INT(ef->id, 1);
    MR_TEST_ASSERT_EQ_INT(el->id, 2);
}

MR_TEST(list, array_init_macro_sizes) {
    mr_list_t one[1] = MR_LISTS_INIT(one, 1);
    mr_list_t many[3] = MR_LISTS_INIT(many, 3);
    mr_size_t i;

    /* Check empty list is */
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&one[0]), MR_TRUE);
    MR_TEST_ASSERT_EQ_PTR(one[0].next, &one[0]);
    MR_TEST_ASSERT_EQ_PTR(one[0].prev, &one[0]);

    /* Check list array sizes */
    for (i = 0; i < MR_ARRAY_SIZE(many); i++) {
        MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&many[i]), MR_TRUE);
        MR_TEST_ASSERT_EQ_PTR(many[i].next, &many[i]);
        MR_TEST_ASSERT_EQ_PTR(many[i].prev, &many[i]);
    }
}

MR_TEST(list, node_as_anchor) {
    test_deep_node_t nodes[4];
    test_deep_node_t *n;
    mr_list_t head;
    mr_list_t *pos;
    int idx;

    /* Init list */
    mr_list_init(&head);
    for (idx = 0; idx < 4; idx++) {
        nodes[idx].id = idx + 1;
    }
    mr_list_add(&head, &nodes[0].link);
    mr_list_add(&head, &nodes[1].link);

    /* Add with a node anchor inserts before that node (tail semantics) */
    mr_list_add(&nodes[0].link, &nodes[2].link);

    /* Insert with a node anchor inserts after that node (head semantics) */
    mr_list_insert(&nodes[1].link, &nodes[3].link);

    /* Check node anchor */
    idx = 0;
    MR_LIST_FOR_EACH(pos, &head) {
        n = MR_LIST_ENTRY(pos, test_deep_node_t, link);
        MR_TEST_ASSERT_EQ_INT(
            n->id, idx == 0 ? 3 : (idx == 1 ? 1 : (idx == 2 ? 2 : 4)));
        idx++;
    }
    MR_TEST_ASSERT_EQ_INT(idx, 4);
    MR_TEST_ASSERT_EQ_PTR(head.next, &nodes[2].link);
    MR_TEST_ASSERT_EQ_PTR(head.prev, &nodes[3].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[2].link.next, &nodes[0].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[0].link.next, &nodes[1].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[1].link.next, &nodes[3].link);
    MR_TEST_ASSERT_EQ_PTR(nodes[3].link.next, &head);
}

MR_TEST(list, move_between_lists_roundtrip) {
    test_deep_node_t n1;
    test_deep_node_t n2;
    test_deep_node_t n3;
    mr_list_t head1;
    mr_list_t head2;

    /* Init list */
    mr_list_init(&head1);
    mr_list_init(&head2);
    n1.id = 1;
    n2.id = 2;
    n3.id = 3;
    mr_list_add(&head1, &n1.link);
    mr_list_add(&head1, &n2.link);
    mr_list_add(&head2, &n3.link);

    /* Move the tail of head1 onto the non empty head2 */
    mr_list_move(&n2.link, &head2);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head1), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(head1.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head1.prev, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &head1);
    MR_TEST_ASSERT_EQ_PTR(n1.link.prev, &head1);
    MR_TEST_ASSERT_EQ_PTR(head2.next, &n3.link);
    MR_TEST_ASSERT_EQ_PTR(head2.prev, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n3.link.next, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.prev, &n3.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.next, &head2);

    /* Move it back, head1 is restored in order */
    mr_list_move(&n2.link, &head1);
    MR_TEST_ASSERT_EQ_PTR(head1.next, &n1.link);
    MR_TEST_ASSERT_EQ_PTR(head1.prev, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n1.link.next, &n2.link);
    MR_TEST_ASSERT_EQ_PTR(n2.link.prev, &n1.link);
    MR_TEST_ASSERT_EQ_INT(mr_list_is_empty(&head2), MR_FALSE);
    MR_TEST_ASSERT_EQ_PTR(head2.next, &n3.link);
    MR_TEST_ASSERT_EQ_PTR(head2.prev, &n3.link);
}
#endif /* defined(MR_USE_TEST) */
