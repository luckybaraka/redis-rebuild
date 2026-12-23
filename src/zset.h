#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "avl.h"
#include "hashtable.h"

// A sorted set: unique names, each with a score. Every member is indexed
// twice, by name in a hash table for O(1) lookup and by (score, name) in
// an AVL tree for ordered and range queries. One ZNode sits in both.
struct ZSet {
    AVLNode *root = nullptr;
    HMap hmap;
};

struct ZNode {
    AVLNode tree;
    HNode hmap;
    double score = 0;
    std::string name;
};

// Add name with score, or move it to the new score if it is already there.
// Returns true if name was added. score must not be NaN.
bool zset_insert(ZSet *zset, const char *name, size_t len, double score);
ZNode *zset_lookup(ZSet *zset, const char *name, size_t len);
// Remove and free node, which must belong to zset.
void zset_delete(ZSet *zset, ZNode *node);
// The first member at or after (score, name) in sorted order, or nullptr.
ZNode *zset_seekge(ZSet *zset, double score, const char *name, size_t len);
// The member offset places from node in sorted order, or nullptr.
ZNode *znode_offset(ZNode *node, int64_t offset);
// Free every member.
void zset_clear(ZSet *zset);
