#include "avl.h"

static uint32_t max_u32(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

static void avl_update(AVLNode *node) {
    node->height = 1 + max_u32(avl_height(node->left), avl_height(node->right));
}

/*
 *      node              child
 *      /  \              /   \
 *     a   child   =>   node   c
 *         /  \         /  \
 *      inner  c       a  inner
 *
 * Returns the new subtree root. The caller relinks it into the parent.
 */
static AVLNode *rot_left(AVLNode *node) {
    AVLNode *parent = node->parent;
    AVLNode *child = node->right;
    AVLNode *inner = child->left;

    node->right = inner;
    if (inner) {
        inner->parent = node;
    }
    child->parent = parent;
    child->left = node;
    node->parent = child;

    avl_update(node);
    avl_update(child);
    return child;
}

// Mirror image of rot_left.
static AVLNode *rot_right(AVLNode *node) {
    AVLNode *parent = node->parent;
    AVLNode *child = node->left;
    AVLNode *inner = child->right;

    node->left = inner;
    if (inner) {
        inner->parent = node;
    }
    child->parent = parent;
    child->right = node;
    node->parent = child;

    avl_update(node);
    avl_update(child);
    return child;
}

// The left subtree is two levels taller than the right. If the extra
// height is on the inside (left child's right side), rotate the child
// first so a single right rotation can fix it.
static AVLNode *avl_fix_left(AVLNode *node) {
    if (avl_height(node->left->left) < avl_height(node->left->right)) {
        node->left = rot_left(node->left);
    }
    return rot_right(node);
}

static AVLNode *avl_fix_right(AVLNode *node) {
    if (avl_height(node->right->right) < avl_height(node->right->left)) {
        node->right = rot_right(node->right);
    }
    return rot_left(node);
}

AVLNode *avl_fix(AVLNode *node) {
    while (true) {
        // Where the (possibly rotated) subtree gets linked back: the
        // parent's child pointer, or a local when node is the root.
        AVLNode *parent = node->parent;
        AVLNode *root = node;
        AVLNode **from = &root;
        if (parent) {
            from = parent->left == node ? &parent->left : &parent->right;
        }

        avl_update(node);
        uint32_t l = avl_height(node->left);
        uint32_t r = avl_height(node->right);
        if (l == r + 2) {
            *from = avl_fix_left(node);
        } else if (l + 2 == r) {
            *from = avl_fix_right(node);
        }

        if (!parent) {
            return *from;
        }
        node = parent;
    }
}
