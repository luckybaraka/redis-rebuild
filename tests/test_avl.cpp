#include <stdlib.h>

#include <set>
#include <vector>

#include "avl.h"
#include "check.h"
#include "hashtable.h"  // container_of

struct Item {
    AVLNode node;
    uint32_t val = 0;
};

struct Tree {
    AVLNode *root = nullptr;
};

static uint32_t val_of(AVLNode *node) {
    return container_of(node, Item, node)->val;
}

// Standard BST insert by the caller, then let the tree rebalance.
// Equal values go right, so duplicates are allowed.
static void add(Tree &t, uint32_t val) {
    Item *item = new Item();
    item->val = val;

    AVLNode *parent = nullptr;
    AVLNode **from = &t.root;
    while (*from) {
        parent = *from;
        from = val < val_of(parent) ? &parent->left : &parent->right;
    }
    *from = &item->node;
    item->node.parent = parent;
    t.root = avl_fix(&item->node);
}

// Find a node holding val, unlink it and free it. Returns false if there
// is none.
static bool del(Tree &t, uint32_t val) {
    AVLNode *cur = t.root;
    while (cur && val_of(cur) != val) {
        cur = val < val_of(cur) ? cur->left : cur->right;
    }
    if (!cur) {
        return false;
    }
    t.root = avl_del(cur);
    delete container_of(cur, Item, node);
    return true;
}

// Check every invariant of the subtree and append its values in order.
// Returns false at the first problem.
static bool verify(AVLNode *parent, AVLNode *node, std::vector<uint32_t> &out) {
    if (!node) {
        return true;
    }
    if (node->parent != parent) {
        return false;
    }
    if (!verify(node, node->left, out)) {
        return false;
    }
    out.push_back(val_of(node));
    if (!verify(node, node->right, out)) {
        return false;
    }

    uint32_t l = avl_height(node->left);
    uint32_t r = avl_height(node->right);
    bool balanced = l == r || l + 1 == r || l == r + 1;
    uint32_t expect_height = 1 + (l > r ? l : r);
    bool counted = node->cnt == 1 + avl_cnt(node->left) + avl_cnt(node->right);
    bool ordered = (!node->left || val_of(node->left) <= val_of(node)) &&
                   (!node->right || val_of(node) <= val_of(node->right));
    return balanced && node->height == expect_height && counted && ordered;
}

// The tree must be valid and hold exactly the values in want.
static bool tree_matches(Tree &t, const std::multiset<uint32_t> &want) {
    std::vector<uint32_t> got;
    if (!verify(nullptr, t.root, got)) {
        return false;
    }
    return got == std::vector<uint32_t>(want.begin(), want.end());
}

static void free_tree(AVLNode *node) {
    if (node) {
        free_tree(node->left);
        free_tree(node->right);
        delete container_of(node, Item, node);
    }
}

static void test_empty_tree() {
    Tree t;
    CHECK(tree_matches(t, {}));
}

// Sorted input is the worst case for a plain BST: it turns into a linked
// list. An AVL tree must stay about log2(n) tall.
static void test_sorted_inserts_stay_balanced() {
    Tree t;
    std::multiset<uint32_t> want;
    for (uint32_t i = 0; i < 1000; i++) {
        add(t, i);
        want.insert(i);
    }
    CHECK(tree_matches(t, want));
    CHECK(avl_height(t.root) <= 15);  // 1.44 * log2(1000) is about 14.4
    free_tree(t.root);
}

static void test_reverse_inserts() {
    Tree t;
    std::multiset<uint32_t> want;
    for (uint32_t i = 1000; i > 0; i--) {
        add(t, i);
        want.insert(i);
    }
    CHECK(tree_matches(t, want));
    free_tree(t.root);
}

// Alternating low and high values make the zig-zag shapes that need the
// double rotation.
static void test_zigzag_inserts() {
    Tree t;
    std::multiset<uint32_t> want;
    for (uint32_t i = 0; i < 500; i++) {
        uint32_t v = i % 2 ? 1000 - i : i;
        add(t, v);
        want.insert(v);
        if (!tree_matches(t, want)) {
            CHECK(tree_matches(t, want));
            break;
        }
    }
    free_tree(t.root);
}

static void test_duplicates() {
    Tree t;
    std::multiset<uint32_t> want;
    for (uint32_t i = 0; i < 100; i++) {
        add(t, i % 3);
        want.insert(i % 3);
    }
    CHECK(tree_matches(t, want));
    free_tree(t.root);
}

static void test_random_inserts() {
    Tree t;
    std::multiset<uint32_t> want;
    srand(10);
    for (int i = 0; i < 2000; i++) {
        uint32_t v = (uint32_t)rand() % 1000;
        add(t, v);
        want.insert(v);
    }
    CHECK(tree_matches(t, want));
    free_tree(t.root);
}

static void test_delete_leaf_and_root() {
    Tree t;
    add(t, 2);
    add(t, 1);
    add(t, 3);
    CHECK(del(t, 1));  // leaf
    CHECK(tree_matches(t, {2, 3}));
    CHECK(del(t, 2));  // root with one child
    CHECK(tree_matches(t, {3}));
    CHECK(del(t, 3));  // last node
    CHECK(t.root == nullptr);
    CHECK(!del(t, 3));
}

// Deleting a node with two children swaps in its successor.
static void test_delete_node_with_two_children() {
    Tree t;
    std::multiset<uint32_t> want;
    for (uint32_t v : {50, 30, 70, 20, 40, 60, 80, 35, 45}) {
        add(t, v);
        want.insert(v);
    }
    for (uint32_t v : {30, 50, 70}) {  // all have two children at this point
        CHECK(del(t, v));
        want.erase(v);
        CHECK(tree_matches(t, want));
    }
    free_tree(t.root);
}

// Every size up to 100, delete every position. Covers the shapes where a
// delete rebalances at each level of the tree.
static void test_delete_every_position() {
    bool ok = true;
    for (uint32_t size = 1; size < 100 && ok; size++) {
        for (uint32_t victim = 0; victim < size && ok; victim++) {
            Tree t;
            std::multiset<uint32_t> want;
            for (uint32_t i = 0; i < size; i++) {
                add(t, i);
                want.insert(i);
            }
            del(t, victim);
            want.erase(victim);
            ok = tree_matches(t, want);
            free_tree(t.root);
        }
    }
    CHECK(ok);
}

// Every size up to 100, insert into every position of a tree that already
// holds the other values.
static void test_insert_every_position() {
    bool ok = true;
    for (uint32_t size = 1; size < 100 && ok; size++) {
        for (uint32_t extra = 0; extra < size && ok; extra++) {
            Tree t;
            std::multiset<uint32_t> want;
            for (uint32_t i = 0; i < size; i++) {
                if (i != extra) {
                    add(t, i);
                    want.insert(i);
                }
            }
            add(t, extra);
            want.insert(extra);
            ok = tree_matches(t, want);
            free_tree(t.root);
        }
    }
    CHECK(ok);
}

// Random inserts and deletes against std::multiset, verifying the whole
// tree after every step.
static void test_random_operations() {
    Tree t;
    std::multiset<uint32_t> want;
    srand(11);
    bool ok = true;
    for (int step = 0; step < 5000 && ok; step++) {
        uint32_t v = (uint32_t)rand() % 300;
        if (rand() % 2) {
            add(t, v);
            want.insert(v);
        } else {
            bool found = want.count(v) > 0;
            ok = del(t, v) == found;
            if (found) {
                want.erase(want.find(v));
            }
        }
        ok = ok && tree_matches(t, want);
    }
    CHECK(ok);
    free_tree(t.root);
}

// Collect nodes in order so tests can start from any of them.
static void in_order(AVLNode *node, std::vector<AVLNode *> &out) {
    if (node) {
        in_order(node->left, out);
        out.push_back(node);
        in_order(node->right, out);
    }
}

// From every node, every offset that stays in range must land on the
// right node, and the first offset past either end must return nullptr.
static void test_offset_from_every_node() {
    bool ok = true;
    for (uint32_t size = 1; size < 60 && ok; size++) {
        Tree t;
        for (uint32_t i = 0; i < size; i++) {
            add(t, i);
        }
        std::vector<AVLNode *> nodes;
        in_order(t.root, nodes);
        for (int64_t start = 0; start < (int64_t)size && ok; start++) {
            for (int64_t off = -start - 1; off <= (int64_t)size - start && ok; off++) {
                AVLNode *got = avl_offset(nodes[start], off);
                int64_t target = start + off;
                if (target < 0 || target >= (int64_t)size) {
                    ok = got == nullptr;
                } else {
                    ok = got == nodes[target];
                }
            }
        }
        free_tree(t.root);
    }
    CHECK(ok);
}

static void test_rank() {
    Tree t;
    srand(12);
    std::multiset<uint32_t> want;
    for (int i = 0; i < 500; i++) {
        uint32_t v = (uint32_t)rand() % 10000;
        add(t, v);
        want.insert(v);
    }
    std::vector<AVLNode *> nodes;
    in_order(t.root, nodes);
    bool ok = true;
    for (size_t i = 0; i < nodes.size(); i++) {
        ok = ok && avl_rank(nodes[i]) == (int64_t)i;
    }
    CHECK(ok);
    free_tree(t.root);
}

int main() {
    RUN(test_empty_tree);
    RUN(test_sorted_inserts_stay_balanced);
    RUN(test_reverse_inserts);
    RUN(test_zigzag_inserts);
    RUN(test_duplicates);
    RUN(test_random_inserts);
    RUN(test_delete_leaf_and_root);
    RUN(test_delete_node_with_two_children);
    RUN(test_delete_every_position);
    RUN(test_insert_every_position);
    RUN(test_random_operations);
    RUN(test_offset_from_every_node);
    RUN(test_rank);
    return check_summary();
}
