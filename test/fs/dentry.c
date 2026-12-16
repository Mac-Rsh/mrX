/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-08-14        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_FS)
#include <mrX.h>
#include "expect.h"

MR_TEST(fs, dentry) {
    mr_dentry_t *dentry;

    /* Reject names that path lookup treats specially */
    dentry = mr_dentry_create(MR_NULL, "%s", "");
    MR_TEST_EXPECT_EQ_PTR(dentry, MR_NULL);
    dentry = mr_dentry_create(MR_NULL, "%s", ".");
    MR_TEST_EXPECT_EQ_PTR(dentry, MR_NULL);
    dentry = mr_dentry_create(MR_NULL, "%s", "..");
    MR_TEST_EXPECT_EQ_PTR(dentry, MR_NULL);

    /* Reject a multi-component name */
    dentry = mr_dentry_create(MR_NULL, "%s", "a/b");
    MR_TEST_EXPECT_EQ_PTR(dentry, MR_NULL);

    /* Keep the global root name available to namespace implementations */
    dentry = mr_dentry_create(MR_NULL, "%s", "/");
    MR_TEST_EXPECT_NE_PTR(dentry, MR_NULL);
    if (dentry) {
        mr_dentry_del(dentry);
    }
}

MR_TEST(fs, dentry_name_and_empty) {
    mr_dentry_t *dentry;

    /* Create dentry */
    dentry = mr_dentry_create(MR_NULL, "file%d", 3);
    MR_TEST_ASSERT_NE_PTR(dentry, MR_NULL);
    if (dentry == MR_NULL) {
        return;
    }

    /* Delete dentry */
    MR_TEST_EXPECT_EQ_INT(mr_strcmp(MR_DENTRY_NAME(dentry), "file3"), 0);
    MR_TEST_EXPECT_EQ_UINT(MR_DENTRY_NAME_LEN(dentry), 5);
    MR_TEST_EXPECT_EQ_INT(mr_dentry_is_empty(dentry), MR_TRUE);
    MR_TEST_EXPECT_EQ_INT(MR_DENTRY_IS_ADDED(dentry), MR_FALSE);
    MR_TEST_EXPECT_NE_PTR(mr_dentry_get(dentry), MR_NULL);
    MR_TEST_EXPECT_EQ_INT(mr_dentry_put(dentry), MR_FALSE);
    mr_dentry_del(dentry);
}
MR_TEST(fs, dentry_lookup_api) {
    mr_dentry_t *result;
    mr_dentry_t *root;
    mr_dentry_t *leaf;
    mr_inode_t *inode;
    mr_dentry_t *a;
    mr_dentry_t *b;

    /* Build root/a/b/leaf */
    root = mr_dentry_create(MR_NULL, "%s", "root");
    FS_EXPECT_EQ_INT("create root", root != MR_NULL, MR_TRUE);
    if (!root) {
        return;
    }
    a = mr_dentry_create(MR_NULL, "%s", "a");
    FS_EXPECT_EQ_INT("create a", a != MR_NULL, MR_TRUE);
    if (!a) {
        mr_dentry_del(root);
        return;
    }
    b = mr_dentry_create(MR_NULL, "%s", "b");
    leaf = mr_dentry_create(MR_NULL, "%s", "leaf");
    FS_EXPECT_EQ_INT("create b and leaf", (b != MR_NULL) && (leaf != MR_NULL),
                     MR_TRUE);
    if ((!b) || (!leaf)) {
        mr_dentry_del(a);
        mr_dentry_del(root);
        return;
    }
    FS_EXPECT_EQ_INT("add a", mr_dentry_add(a, root), 0);
    FS_EXPECT_EQ_INT("add b", mr_dentry_add(b, a), 0);
    FS_EXPECT_EQ_INT("add leaf", mr_dentry_add(leaf, b), 0);

    /* A plain multi-component path resolves to the leaf */
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve a/b/leaf",
                     mr_dentry_lookup(root, MR_NULL, "a/b/leaf", &result), 0);
    FS_EXPECT_EQ_INT("resolved leaf", result == leaf, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }

    /* Dot components are skipped and dot-dot climbs the tree */
    result = MR_NULL;
    FS_EXPECT_EQ_INT(
        "resolve dots",
        mr_dentry_lookup(root, MR_NULL, "a/./b/../b/leaf", &result), 0);
    FS_EXPECT_EQ_INT("dots resolved leaf", result == leaf, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }

    /* Leading, trailing and repeated slashes resolve to the start or leaf */
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve slash path",
                     mr_dentry_lookup(root, MR_NULL, "/a/b/", &result), 0);
    FS_EXPECT_EQ_INT("slash resolved b", result == b, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve bare slashes",
                     mr_dentry_lookup(root, MR_NULL, "//", &result), 0);
    FS_EXPECT_EQ_INT("slashes resolved root", result == root, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }

    /* The limit clamps dot-dot at the given dentry */
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve clamped dot-dot",
                     mr_dentry_lookup(root, b, "a/b/..", &result), 0);
    FS_EXPECT_EQ_INT("dot-dot stopped at limit", result == b, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve unclamped dot-dot",
                     mr_dentry_lookup(root, MR_NULL, "a/b/..", &result), 0);
    FS_EXPECT_EQ_INT("dot-dot reached parent", result == a, MR_TRUE);
    if (result) {
        mr_dentry_put(result);
    }

    /* A missing component on an unbacked tree reports not found */
    result = MR_NULL;
    FS_EXPECT_EQ_INT("resolve missing leaf",
                     mr_dentry_lookup(root, MR_NULL, "a/missing", &result),
                     -MR_ENOENT);
    FS_EXPECT_EQ_INT("missing leaf result", result == MR_NULL, MR_TRUE);

    /* Walking through a non-directory inode is rejected */
    inode = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("create inode", inode != MR_NULL, MR_TRUE);
    if (inode) {
        FS_EXPECT_EQ_INT("instantiate leaf", mr_dentry_instantiate(leaf, inode),
                         0);
        result = MR_NULL;
        FS_EXPECT_EQ_INT("resolve through file",
                         mr_dentry_lookup(root, MR_NULL, "a/b/leaf/x", &result),
                         -MR_ENOTDIR);
        FS_EXPECT_EQ_INT("uninstantiate leaf", mr_dentry_uninstantiate(leaf),
                         0);
        mr_inode_put(inode);
    }

    /* Teardown */
    FS_EXPECT_EQ_INT("del leaf", mr_dentry_del(leaf), 0);
    FS_EXPECT_EQ_INT("del b", mr_dentry_del(b), 0);
    FS_EXPECT_EQ_INT("del a", mr_dentry_del(a), 0);
    FS_EXPECT_EQ_INT("del root", mr_dentry_del(root), 0);
    return;
}
MR_TEST(fs, dentry_ops) {
    mr_dentry_t *parent;
    mr_dentry_t *child;
    mr_dentry_t *other;
    mr_dentry_t *root;
    mr_inode_t *inode;
    mr_dentry_t *got;
    mr_err_t ret;

    /* Anchor root so parents can be added into a real tree */
    root = mr_dentry_create(MR_NULL, "%s", "root");
    FS_EXPECT_EQ_INT("create root", root != MR_NULL, MR_TRUE);
    if (!root) {
        return;
    }

    /* Short inline name */
    parent = mr_dentry_create(MR_NULL, "%s", "p");
    FS_EXPECT_EQ_INT("create parent", parent != MR_NULL, MR_TRUE);
    if (!parent) {
        mr_dentry_del(root);
        return;
    }
    FS_EXPECT_EQ_INT("add parent", mr_dentry_add(parent, root), 0);

    /* Create dentry */
    child = mr_dentry_create(MR_NULL, "%s", "c");
    FS_EXPECT_EQ_INT("create child", child != MR_NULL, MR_TRUE);
    if (!child) {
        mr_dentry_del(parent);
        mr_dentry_del(root);
        return;
    }

    /* Add child under parent */
    ret = mr_dentry_add(child, parent);
    FS_EXPECT_EQ_INT("add child", ret, 0);

    /* Duplicate add is busy */
    FS_EXPECT_EQ_INT("add again", mr_dentry_add(child, parent), -MR_EBUSY);

    /* Name clash */
    other = mr_dentry_create(MR_NULL, "%s", "c");
    FS_EXPECT_EQ_INT("create clash", other != MR_NULL, MR_TRUE);
    if (other) {
        FS_EXPECT_EQ_INT("add clash", mr_dentry_add(other, parent), -MR_EEXIST);
        mr_dentry_del(other);
    }

    /* Long name uses heap storage beyond the inline buffer */
    other = mr_dentry_create(MR_NULL, "%s", "longname");
    FS_EXPECT_EQ_INT("create long name", other != MR_NULL, MR_TRUE);
    if (other) {
        FS_EXPECT_EQ_INT("add long name", mr_dentry_add(other, parent), 0);
        FS_EXPECT_EQ_INT("parent not empty", mr_dentry_is_empty(parent),
                         MR_FALSE);

        /* child_get by index */
        got = mr_dentry_child_get(parent, 0);
        FS_EXPECT_EQ_INT("child_get 0", got != MR_NULL, MR_TRUE);
        if (got) {
            mr_dentry_put(got);
        }
        got = mr_dentry_child_get(parent, 1);
        FS_EXPECT_EQ_INT("child_get 1", got != MR_NULL, MR_TRUE);
        if (got) {
            mr_dentry_put(got);
        }
        got = mr_dentry_child_get(parent, 2);
        FS_EXPECT_EQ_INT("child_get oor", got == MR_NULL, MR_TRUE);

        /* Cannot add parent under its own child (subtree cycle) */
        FS_EXPECT_EQ_INT("add parent into child", mr_dentry_add(parent, other),
                         -MR_EPERM);

        /* Remove long name then delete */
        FS_EXPECT_EQ_INT("remove long name", mr_dentry_remove(other), 0);
        FS_EXPECT_EQ_INT("del long name", mr_dentry_del(other), 0);
    }

    /* Instantiate / uninstantiate */
    inode = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("create inode", inode != MR_NULL, MR_TRUE);
    if (inode) {
        FS_EXPECT_EQ_INT("instantiate", mr_dentry_instantiate(child, inode), 0);
        FS_EXPECT_EQ_INT("instantiate twice",
                         mr_dentry_instantiate(child, inode), -MR_EBUSY);
        FS_EXPECT_EQ_INT("uninstantiate", mr_dentry_uninstantiate(child), 0);
        mr_inode_put(inode);
    }

    /* Move rename namespace-only to a sibling destination parent */
    other = mr_dentry_create(MR_NULL, "%s", "dst");
    FS_EXPECT_EQ_INT("create dst parent", other != MR_NULL, MR_TRUE);
    if (other) {
        FS_EXPECT_EQ_INT("add dst parent", mr_dentry_add(other, root), 0);
        FS_EXPECT_EQ_INT("move child", mr_dentry_move(child, other, "moved"),
                         0);
        FS_EXPECT_EQ_INT("old parent empty", mr_dentry_is_empty(parent),
                         MR_TRUE);
        FS_EXPECT_EQ_INT("new parent not empty", mr_dentry_is_empty(other),
                         MR_FALSE);
        FS_EXPECT_EQ_INT("move same name noop",
                         mr_dentry_move(child, other, "moved"), 0);
        FS_EXPECT_EQ_INT("move slash name",
                         mr_dentry_move(child, other, "has/slash"), -MR_EINVAL);
        got = mr_dentry_create(MR_NULL, "%s", "taken");
        FS_EXPECT_EQ_INT("create taken", got != MR_NULL, MR_TRUE);
        if (got) {
            FS_EXPECT_EQ_INT("add taken", mr_dentry_add(got, other), 0);
            FS_EXPECT_EQ_INT("move onto taken",
                             mr_dentry_move(child, other, "taken"), -MR_EEXIST);
            FS_EXPECT_EQ_INT("remove taken", mr_dentry_remove(got), 0);
            FS_EXPECT_EQ_INT("del taken", mr_dentry_del(got), 0);
        }

        /* Move destination parent into its own child subtree */
        FS_EXPECT_EQ_INT("move into self subtree",
                         mr_dentry_move(other, child, "loop"), -MR_EINVAL);

        FS_EXPECT_EQ_INT("remove moved child", mr_dentry_remove(child), 0);
        FS_EXPECT_EQ_INT("remove dst parent", mr_dentry_remove(other), 0);
        FS_EXPECT_EQ_INT("del dst parent", mr_dentry_del(other), 0);
    }

    /* Delete dentry */
    FS_EXPECT_EQ_INT("del child", mr_dentry_del(child), 0);
    FS_EXPECT_EQ_INT("remove parent", mr_dentry_remove(parent), 0);
    FS_EXPECT_EQ_INT("del parent", mr_dentry_del(parent), 0);
    FS_EXPECT_EQ_INT("del root", mr_dentry_del(root), 0);
    return;
}
/* ==== from dentry_fsops.c ==== */
/* Backend rename callback recorder */
static mr_size_t __fsops_rename_calls;
static mr_bool_t __fsops_rename_fail;

static mr_err_t fsops_inode_rename(mr_inode_t *old_dir, mr_dentry_t *old_dentry,
                                   mr_inode_t *new_dir,
                                   mr_dentry_t *new_dentry) {
    MR_IGNORE(old_dir);
    MR_IGNORE(old_dentry);
    MR_IGNORE(new_dir);
    MR_IGNORE(new_dentry);

    __fsops_rename_calls++;
    return __fsops_rename_fail ? -MR_EIO : 0;
}

/* Backend unlink callback recorder */
static mr_size_t __fsops_unlink_calls;
static mr_bool_t __fsops_unlink_fail;
static const char *__fsops_unlink_name;

static mr_err_t fsops_inode_unlink(mr_inode_t *dir, const char *name) {
    MR_IGNORE(dir);

    __fsops_unlink_calls++;
    __fsops_unlink_name = name;
    return __fsops_unlink_fail ? -MR_EIO : 0;
}

static const mr_inode_ops_t __fsops_dir_ops = {
    .rename = fsops_inode_rename,
    .unlink = fsops_inode_unlink,
};

MR_TEST(fs, dentry_rename_api) {
    mr_dentry_t *child2;
    mr_dentry_t *childq;
    mr_dentry_t *child;
    mr_dentry_t *root;
    mr_inode_t *dir1;
    mr_inode_t *dir2;
    mr_inode_t *file;
    mr_dentry_t *p1;
    mr_dentry_t *p2;
    mr_dentry_t *q1;
    mr_dentry_t *q2;

    /* Prepare test data */
    __fsops_rename_calls = 0;
    __fsops_rename_fail = MR_FALSE;

    /* Build two backed parents and two unbacked parents under a root */
    root = mr_dentry_create(MR_NULL, "%s", "root");
    FS_EXPECT_EQ_INT("create root", root != MR_NULL, MR_TRUE);
    if (!root) {
        return;
    }
    dir1 = mr_inode_create(MR_INODE_DIR, &__fsops_dir_ops, MR_NULL, MR_NULL);
    dir2 = mr_inode_create(MR_INODE_DIR, &__fsops_dir_ops, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("create dir inodes",
                     (dir1 != MR_NULL) && (dir2 != MR_NULL), MR_TRUE);
    if ((!dir1) || (!dir2)) {
        if (dir1) {
            mr_inode_put(dir1);
        }
        if (dir2) {
            mr_inode_put(dir2);
        }
        mr_dentry_del(root);
        return;
    }
    p1 = mr_dentry_create(MR_NULL, "%s", "p1");
    p2 = mr_dentry_create(MR_NULL, "%s", "p2");
    q1 = mr_dentry_create(MR_NULL, "%s", "q1");
    q2 = mr_dentry_create(MR_NULL, "%s", "q2");
    FS_EXPECT_EQ_INT("create parents",
                     (p1 != MR_NULL) && (p2 != MR_NULL) && (q1 != MR_NULL)
                         && (q2 != MR_NULL),
                     MR_TRUE);
    if ((!p1) || (!p2) || (!q1) || (!q2)) {
        if (p1) {
            mr_dentry_del(p1);
        }
        if (p2) {
            mr_dentry_del(p2);
        }
        if (q1) {
            mr_dentry_del(q1);
        }
        if (q2) {
            mr_dentry_del(q2);
        }
        mr_dentry_del(root);
        mr_inode_put(dir1);
        mr_inode_put(dir2);
        return;
    }
    FS_EXPECT_EQ_INT("add p1", mr_dentry_add(p1, root), 0);
    FS_EXPECT_EQ_INT("add p2", mr_dentry_add(p2, root), 0);
    FS_EXPECT_EQ_INT("add q1", mr_dentry_add(q1, root), 0);
    FS_EXPECT_EQ_INT("add q2", mr_dentry_add(q2, root), 0);
    FS_EXPECT_EQ_INT("bind dir1", mr_dentry_instantiate(p1, dir1), 0);
    FS_EXPECT_EQ_INT("bind dir2", mr_dentry_instantiate(p2, dir2), 0);

    /* Create dentry */
    child = mr_dentry_create(MR_NULL, "%s", "c");
    child2 = mr_dentry_create(MR_NULL, "%s", "c2");
    childq = mr_dentry_create(MR_NULL, "%s", "cq");
    FS_EXPECT_EQ_INT("create children",
                     (child != MR_NULL) && (child2 != MR_NULL)
                         && (childq != MR_NULL),
                     MR_TRUE);
    if ((!child) || (!child2) || (!childq)) {
        if (child) {
            mr_dentry_del(child);
        }
        if (child2) {
            mr_dentry_del(child2);
        }
        if (childq) {
            mr_dentry_del(childq);
        }
        mr_dentry_uninstantiate(p2);
        mr_dentry_uninstantiate(p1);
        mr_dentry_del(q2);
        mr_dentry_del(q1);
        mr_dentry_del(p2);
        mr_dentry_del(p1);
        mr_dentry_del(root);
        mr_inode_put(dir1);
        mr_inode_put(dir2);
        return;
    }
    file = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("create file inode", file != MR_NULL, MR_TRUE);
    if (file) {
        FS_EXPECT_EQ_INT("bind file", mr_dentry_instantiate(child, file), 0);
    }
    FS_EXPECT_EQ_INT("add child", mr_dentry_add(child, p1), 0);
    FS_EXPECT_EQ_INT("add child2", mr_dentry_add(child2, p1), 0);
    FS_EXPECT_EQ_INT("add childq", mr_dentry_add(childq, q1), 0);

    /* An existing destination name is rejected before the backend callback */
    FS_EXPECT_EQ_INT("rename onto child2", mr_dentry_rename(child, p1, "c2"),
                     -MR_EEXIST);
    FS_EXPECT_EQ_INT("rename callback not called",
                     (mr_int64_t)__fsops_rename_calls, 0);

    /* A slash in the destination name is invalid */
    FS_EXPECT_EQ_INT("rename slash name", mr_dentry_rename(child, p2, "x/y"),
                     -MR_EINVAL);

    /* Rename without backed parents is rejected and the tree is unchanged */
    FS_EXPECT_EQ_INT("rename unbacked parents",
                     mr_dentry_rename(childq, q2, "moved"), -MR_ENOENT);
    FS_EXPECT_EQ_INT("childq still in q1", mr_dentry_is_empty(q1), MR_FALSE);

    /* A failing backend rename keeps the source in place */
    __fsops_rename_fail = MR_TRUE;
    FS_EXPECT_EQ_INT("rename backend failure",
                     mr_dentry_rename(child, p2, "moved"), -MR_EIO);
    __fsops_rename_fail = MR_FALSE;
    FS_EXPECT_EQ_INT("source parent keeps children", mr_dentry_is_empty(p1),
                     MR_FALSE);
    FS_EXPECT_EQ_INT("destination parent empty", mr_dentry_is_empty(p2),
                     MR_TRUE);
    FS_EXPECT_EQ_INT("failure reached backend",
                     (mr_int64_t)__fsops_rename_calls, 1);

    /* A successful backend rename moves and renames the dentry */
    FS_EXPECT_EQ_INT("rename child", mr_dentry_rename(child, p2, "moved"), 0);
    FS_EXPECT_EQ_INT("rename callback called twice",
                     (mr_int64_t)__fsops_rename_calls, 2);
    FS_EXPECT_EQ_INT("old parent keeps child2", mr_dentry_is_empty(p1),
                     MR_FALSE);
    FS_EXPECT_EQ_INT("new parent has child", mr_dentry_is_empty(p2), MR_FALSE);

    /* Teardown */
    FS_EXPECT_EQ_INT("del child", mr_dentry_del(child), 0);
    FS_EXPECT_EQ_INT("del child2", mr_dentry_del(child2), 0);
    FS_EXPECT_EQ_INT("del childq", mr_dentry_del(childq), 0);
    if (file) {
        mr_inode_put(file);
    }
    FS_EXPECT_EQ_INT("unbind dir2", mr_dentry_uninstantiate(p2), 0);
    FS_EXPECT_EQ_INT("unbind dir1", mr_dentry_uninstantiate(p1), 0);
    FS_EXPECT_EQ_INT("del q2", mr_dentry_del(q2), 0);
    FS_EXPECT_EQ_INT("del q1", mr_dentry_del(q1), 0);
    FS_EXPECT_EQ_INT("del p2", mr_dentry_del(p2), 0);
    FS_EXPECT_EQ_INT("del p1", mr_dentry_del(p1), 0);
    FS_EXPECT_EQ_INT("del root", mr_dentry_del(root), 0);
    mr_inode_put(dir1);
    mr_inode_put(dir2);
    return;
}

MR_TEST(fs, dentry_unlink_api) {
    mr_inode_t *leaf_reg;
    mr_inode_t *data_reg;
    mr_inode_t *sub_dir;
    mr_dentry_t *ghost;
    mr_dentry_t *inreg;
    mr_dentry_t *child;
    mr_dentry_t *root;
    mr_dentry_t *leaf;
    mr_dentry_t *sub;
    mr_inode_t *dir2;
    mr_dentry_t *p2;
    mr_dentry_t *pr;
    mr_inode_t *dir;
    mr_inode_t *reg;
    mr_dentry_t *p;

    /* Prepare test data */
    __fsops_unlink_calls = 0;
    __fsops_unlink_fail = MR_FALSE;
    __fsops_unlink_name = MR_NULL;

    /* Parent p carries an unlink callback, parent p2 does not */
    root = mr_dentry_create(MR_NULL, "%s", "root");
    FS_EXPECT_EQ_INT("create root", root != MR_NULL, MR_TRUE);
    if (!root) {
        return;
    }
    dir = mr_inode_create(MR_INODE_DIR, &__fsops_dir_ops, MR_NULL, MR_NULL);
    dir2 = mr_inode_create(MR_INODE_DIR, MR_NULL, MR_NULL, MR_NULL);
    reg = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    sub_dir = mr_inode_create(MR_INODE_DIR, MR_NULL, MR_NULL, MR_NULL);
    leaf_reg = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    data_reg = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
    FS_EXPECT_EQ_INT("create inodes",
                     (dir != MR_NULL) && (dir2 != MR_NULL) && (reg != MR_NULL)
                         && (sub_dir != MR_NULL) && (leaf_reg != MR_NULL)
                         && (data_reg != MR_NULL),
                     MR_TRUE);
    p = mr_dentry_create(MR_NULL, "%s", "p");
    p2 = mr_dentry_create(MR_NULL, "%s", "p2");
    pr = mr_dentry_create(MR_NULL, "%s", "pr");
    FS_EXPECT_EQ_INT("create parents",
                     (p != MR_NULL) && (p2 != MR_NULL) && (pr != MR_NULL),
                     MR_TRUE);
    if ((!dir) || (!dir2) || (!reg) || (!sub_dir) || (!leaf_reg) || (!data_reg)
        || (!p) || (!p2) || (!pr)) {
        if (p) {
            mr_dentry_del(p);
        }
        if (p2) {
            mr_dentry_del(p2);
        }
        if (pr) {
            mr_dentry_del(pr);
        }
        mr_dentry_del(root);
        if (dir) {
            mr_inode_put(dir);
        }
        if (dir2) {
            mr_inode_put(dir2);
        }
        if (reg) {
            mr_inode_put(reg);
        }
        if (sub_dir) {
            mr_inode_put(sub_dir);
        }
        if (leaf_reg) {
            mr_inode_put(leaf_reg);
        }
        if (data_reg) {
            mr_inode_put(data_reg);
        }
        return;
    }
    FS_EXPECT_EQ_INT("add p", mr_dentry_add(p, root), 0);
    FS_EXPECT_EQ_INT("add p2", mr_dentry_add(p2, root), 0);
    FS_EXPECT_EQ_INT("add pr", mr_dentry_add(pr, root), 0);
    FS_EXPECT_EQ_INT("bind dir", mr_dentry_instantiate(p, dir), 0);
    FS_EXPECT_EQ_INT("bind dir2", mr_dentry_instantiate(p2, dir2), 0);
    FS_EXPECT_EQ_INT("bind reg parent", mr_dentry_instantiate(pr, reg), 0);

    /* A child without an inode cannot be unlinked */
    ghost = mr_dentry_create(MR_NULL, "%s", "ghost");
    FS_EXPECT_EQ_INT("create ghost", ghost != MR_NULL, MR_TRUE);
    if (ghost) {
        FS_EXPECT_EQ_INT("add ghost", mr_dentry_add(ghost, p), 0);
        FS_EXPECT_EQ_INT("unlink ghost", mr_dentry_unlink(ghost), -MR_ENOENT);
        FS_EXPECT_EQ_INT("del ghost", mr_dentry_del(ghost), 0);
    }

    /* A non-directory parent rejects unlink */
    inreg = mr_dentry_create(MR_NULL, "%s", "inreg");
    FS_EXPECT_EQ_INT("create inreg", inreg != MR_NULL, MR_TRUE);
    if (inreg) {
        mr_inode_t *inreg_reg
            = mr_inode_create(MR_INODE_REG, MR_NULL, MR_NULL, MR_NULL);
        if (inreg_reg) {
            FS_EXPECT_EQ_INT("bind inreg inode",
                             mr_dentry_instantiate(inreg, inreg_reg), 0);
        }
        FS_EXPECT_EQ_INT("add inreg", mr_dentry_add(inreg, pr), 0);
        FS_EXPECT_EQ_INT("unlink in non-dir parent", mr_dentry_unlink(inreg),
                         -MR_ENOTDIR);
        FS_EXPECT_EQ_INT("del inreg", mr_dentry_del(inreg), 0);
        if (inreg_reg) {
            mr_inode_put(inreg_reg);
        }
    }

    /* A non-empty subdirectory cannot be unlinked without a callback */
    sub = mr_dentry_create(MR_NULL, "%s", "sub");
    leaf = mr_dentry_create(MR_NULL, "%s", "leaf");
    FS_EXPECT_EQ_INT("create sub and leaf",
                     (sub != MR_NULL) && (leaf != MR_NULL), MR_TRUE);
    if ((!sub) || (!leaf)) {
        if (sub) {
            mr_dentry_del(sub);
        }
        if (leaf) {
            mr_dentry_del(leaf);
        }
    } else {
        FS_EXPECT_EQ_INT("bind sub dir", mr_dentry_instantiate(sub, sub_dir),
                         0);
        FS_EXPECT_EQ_INT("bind leaf reg", mr_dentry_instantiate(leaf, leaf_reg),
                         0);
        FS_EXPECT_EQ_INT("add sub", mr_dentry_add(sub, p2), 0);
        FS_EXPECT_EQ_INT("add leaf", mr_dentry_add(leaf, sub), 0);
        FS_EXPECT_EQ_INT("unlink non-empty dir", mr_dentry_unlink(sub),
                         -MR_ENOTEMPTY);
        FS_EXPECT_EQ_INT("unlink leaf", mr_dentry_unlink(leaf), 0);
        FS_EXPECT_EQ_INT("unlink emptied dir", mr_dentry_unlink(sub), 0);
        FS_EXPECT_EQ_INT("sub parent empty", mr_dentry_is_empty(p2), MR_TRUE);
    }

    /* A failing backend unlink keeps the entry attached */
    child = mr_dentry_create(MR_NULL, "%s", "data");
    FS_EXPECT_EQ_INT("create data", child != MR_NULL, MR_TRUE);
    if (child) {
        FS_EXPECT_EQ_INT("bind data reg",
                         mr_dentry_instantiate(child, data_reg), 0);
        FS_EXPECT_EQ_INT("add data", mr_dentry_add(child, p), 0);
        __fsops_unlink_fail = MR_TRUE;
        FS_EXPECT_EQ_INT("unlink backend failure", mr_dentry_unlink(child),
                         -MR_EIO);
        __fsops_unlink_fail = MR_FALSE;
        FS_EXPECT_EQ_INT("failure reached backend",
                         (mr_int64_t)__fsops_unlink_calls, 1);
        if (__fsops_unlink_name) {
            FS_EXPECT_EQ_INT("backend got the entry name",
                             mr_strcmp(__fsops_unlink_name, "data"), 0);
        }
        FS_EXPECT_EQ_INT("entry still attached", mr_dentry_is_empty(p),
                         MR_FALSE);

        /* A successful unlink detaches and retires the entry */
        __fsops_unlink_calls = 0;
        FS_EXPECT_EQ_INT("unlink data", mr_dentry_unlink(child), 0);
        FS_EXPECT_EQ_INT("unlink reached backend",
                         (mr_int64_t)__fsops_unlink_calls, 1);
        FS_EXPECT_EQ_INT("parent empty after unlink", mr_dentry_is_empty(p),
                         MR_TRUE);
    }

    /* Teardown. Unlinked entries release their own inode references */
    FS_EXPECT_EQ_INT("unbind dir2", mr_dentry_uninstantiate(p2), 0);
    FS_EXPECT_EQ_INT("unbind reg parent", mr_dentry_uninstantiate(pr), 0);
    FS_EXPECT_EQ_INT("unbind dir", mr_dentry_uninstantiate(p), 0);
    FS_EXPECT_EQ_INT("del pr", mr_dentry_del(pr), 0);
    FS_EXPECT_EQ_INT("del p2", mr_dentry_del(p2), 0);
    FS_EXPECT_EQ_INT("del p", mr_dentry_del(p), 0);
    FS_EXPECT_EQ_INT("del root", mr_dentry_del(root), 0);
    mr_inode_put(dir);
    mr_inode_put(dir2);
    mr_inode_put(reg);
    mr_inode_put(sub_dir);
    mr_inode_put(leaf_reg);
    mr_inode_put(data_reg);
    return;
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_FS) */
