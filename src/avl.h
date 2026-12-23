#pragma once

#include <stdint.h>

// Intrusive AVL tree node. Like HNode, callers embed it in their own
// struct. The tree only balances; searching and comparing are left to the
// caller, who knows what the keys are.
struct AVLNode {
    AVLNode *parent = nullptr;
    AVLNode *left = nullptr;
    AVLNode *right = nullptr;
    uint32_t height = 1;  // of the subtree rooted here; a leaf is 1
};

inline void avl_init(AVLNode *node) {
    *node = AVLNode{};
}

inline uint32_t avl_height(const AVLNode *node) {
    return node ? node->height : 0;
}

// Call after linking a new leaf into the tree, or after changing a node's
// children. Walks up to the root restoring balance, and returns the new
// root.
AVLNode *avl_fix(AVLNode *node);

// Unlink node from its tree and return the new root. The node itself is
// not freed.
AVLNode *avl_del(AVLNode *node);
