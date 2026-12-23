#include "zset.h"

#include <assert.h>
#include <string.h>

// A name to look up, without building a whole ZNode for it.
struct HKey {
    HNode node;
    const char *name = nullptr;
    size_t len = 0;
};

// hm_lookup passes the stored node first and the probe second.
static bool hcmp(HNode *node, HNode *key) {
    ZNode *znode = container_of(node, ZNode, hmap);
    HKey *hkey = container_of(key, HKey, node);
    return znode->name.size() == hkey->len &&
           memcmp(znode->name.data(), hkey->name, hkey->len) == 0;
}

// Is lhs ordered before (score, name)? By score first, then by name
// bytewise, with a shorter name first when one is a prefix of the other.
static bool zless(AVLNode *lhs, double score, const char *name, size_t len) {
    ZNode *zl = container_of(lhs, ZNode, tree);
    if (zl->score != score) {
        return zl->score < score;
    }
    size_t common = zl->name.size() < len ? zl->name.size() : len;
    int rv = memcmp(zl->name.data(), name, common);
    if (rv != 0) {
        return rv < 0;
    }
    return zl->name.size() < len;
}

static bool zless(AVLNode *lhs, AVLNode *rhs) {
    ZNode *zr = container_of(rhs, ZNode, tree);
    return zless(lhs, zr->score, zr->name.data(), zr->name.size());
}

static void tree_insert(ZSet *zset, ZNode *node) {
    AVLNode *parent = nullptr;
    AVLNode **from = &zset->root;
    while (*from) {
        parent = *from;
        from = zless(&node->tree, parent) ? &parent->left : &parent->right;
    }
    *from = &node->tree;
    node->tree.parent = parent;
    zset->root = avl_fix(&node->tree);
}

// A new score can move the node anywhere in the order, so take it out of
// the tree and put it back. The hash table entry is unaffected.
static void zset_update(ZSet *zset, ZNode *node, double score) {
    if (node->score == score) {
        return;
    }
    zset->root = avl_del(&node->tree);
    avl_init(&node->tree);
    node->score = score;
    tree_insert(zset, node);
}

bool zset_insert(ZSet *zset, const char *name, size_t len, double score) {
    if (ZNode *node = zset_lookup(zset, name, len)) {
        zset_update(zset, node, score);
        return false;
    }
    ZNode *node = new ZNode();
    node->score = score;
    node->name.assign(name, len);
    node->hmap.hcode = str_hash((const uint8_t *)name, len);
    hm_insert(&zset->hmap, &node->hmap);
    tree_insert(zset, node);
    return true;
}

ZNode *zset_lookup(ZSet *zset, const char *name, size_t len) {
    if (!zset->root) {
        return nullptr;
    }
    HKey key;
    key.node.hcode = str_hash((const uint8_t *)name, len);
    key.name = name;
    key.len = len;
    HNode *found = hm_lookup(&zset->hmap, &key.node, hcmp);
    return found ? container_of(found, ZNode, hmap) : nullptr;
}

void zset_delete(ZSet *zset, ZNode *node) {
    HKey key;
    key.node.hcode = node->hmap.hcode;
    key.name = node->name.data();
    key.len = node->name.size();
    HNode *found = hm_delete(&zset->hmap, &key.node, hcmp);
    assert(found == &node->hmap);
    (void)found;

    zset->root = avl_del(&node->tree);
    delete node;
}

// Walk down keeping the last node that is not less than the target. That
// is the smallest member at or after it.
ZNode *zset_seekge(ZSet *zset, double score, const char *name, size_t len) {
    AVLNode *found = nullptr;
    for (AVLNode *node = zset->root; node;) {
        if (zless(node, score, name, len)) {
            node = node->right;
        } else {
            found = node;
            node = node->left;
        }
    }
    return found ? container_of(found, ZNode, tree) : nullptr;
}

ZNode *znode_offset(ZNode *node, int64_t offset) {
    AVLNode *target = node ? avl_offset(&node->tree, offset) : nullptr;
    return target ? container_of(target, ZNode, tree) : nullptr;
}

static void tree_free(AVLNode *node) {
    if (node) {
        tree_free(node->left);
        tree_free(node->right);
        delete container_of(node, ZNode, tree);
    }
}

void zset_clear(ZSet *zset) {
    hm_clear(&zset->hmap);
    tree_free(zset->root);
    zset->root = nullptr;
}
