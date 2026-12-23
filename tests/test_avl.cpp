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
    bool ordered = (!node->left || val_of(node->left) <= val_of(node)) &&
                   (!node->right || val_of(node) <= val_of(node->right));
    return balanced && node->height == expect_height && ordered;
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

int main() {
    RUN(test_empty_tree);
    RUN(test_sorted_inserts_stay_balanced);
    RUN(test_reverse_inserts);
    RUN(test_zigzag_inserts);
    RUN(test_duplicates);
    RUN(test_random_inserts);
    return check_summary();
}
