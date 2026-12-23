#include "avl.h"

#include <assert.h>

static uint32_t max_u32(uint32_t a, uint32_t b) {
    return a > b ? a : b;
}

static void avl_update(AVLNode *node) {
    node->height = 1 + max_u32(avl_height(node->left), avl_height(node->right));
    node->cnt = 1 + avl_cnt(node->left) + avl_cnt(node->right);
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

// Delete a node with at most one child: its child (or nothing) takes its
// place.
static AVLNode *avl_del_easy(AVLNode *node) {
    assert(!node->left || !node->right);
    AVLNode *child = node->left ? node->left : node->right;
    AVLNode *parent = node->parent;
    if (child) {
        child->parent = parent;
    }
    if (!parent) {
        return child;  // deleted the root
    }
    AVLNode **from = parent->left == node ? &parent->left : &parent->right;
    *from = child;
    return avl_fix(parent);
}

AVLNode *avl_del(AVLNode *node) {
    if (!node->left || !node->right) {
        return avl_del_easy(node);
    }

    // Two children. The in-order successor (leftmost node of the right
    // subtree) has no left child, so it is easy to unlink. Do that, then
    // put the successor where node was.
    AVLNode *victim = node->right;
    while (victim->left) {
        victim = victim->left;
    }
    AVLNode *root = avl_del_easy(victim);

    // Read node's links only now: rebalancing above may have changed them.
    *victim = *node;
    if (victim->left) {
        victim->left->parent = victim;
    }
    if (victim->right) {
        victim->right->parent = victim;
    }
    AVLNode **from = &root;
    if (AVLNode *parent = node->parent) {
        from = parent->left == node ? &parent->left : &parent->right;
    }
    *from = victim;
    return root;
}

// Walk toward the target using subtree counts. pos is the rank of the
// current node relative to the start. Go down when the target is inside
// a child subtree, otherwise go up and adjust pos for the part of the
// tree being left behind.
AVLNode *avl_offset(AVLNode *node, int64_t offset) {
    int64_t pos = 0;
    while (offset != pos) {
        if (pos < offset && pos + avl_cnt(node->right) >= offset) {
            node = node->right;
            pos += avl_cnt(node->left) + 1;
        } else if (pos > offset && pos - avl_cnt(node->left) <= offset) {
            node = node->left;
            pos -= avl_cnt(node->right) + 1;
        } else {
            AVLNode *parent = node->parent;
            if (!parent) {
                return nullptr;
            }
            if (parent->right == node) {
                pos -= avl_cnt(node->left) + 1;
            } else {
                pos += avl_cnt(node->right) + 1;
            }
            node = parent;
        }
    }
    return node;
}

int64_t avl_rank(const AVLNode *node) {
    int64_t rank = avl_cnt(node->left);
    for (; node->parent; node = node->parent) {
        if (node->parent->right == node) {
            rank += avl_cnt(node->parent->left) + 1;  // parent and its left side come first
        }
    }
    return rank;
}
