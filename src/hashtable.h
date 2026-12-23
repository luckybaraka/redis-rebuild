#pragma once

#include <stddef.h>
#include <stdint.h>

// Intrusive hash table with chaining. The table never owns or sees the
// data: callers embed an HNode in their own struct and recover the struct
// with container_of.
struct HNode {
    HNode *next = nullptr;
    uint64_t hcode = 0;  // hash of the key, set by the caller
};

// One fixed-size table. Size is a power of two so a slot is hcode & mask.
struct HTab {
    HNode **tab = nullptr;
    size_t mask = 0;
    size_t size = 0;  // number of nodes stored
};

struct HMap {
    HTab newer;
};

// eq compares the keys of two nodes. It is only called when hcodes match.
typedef bool (*HNodeEq)(HNode *, HNode *);

HNode *hm_lookup(HMap *hmap, HNode *key, HNodeEq eq);
void hm_insert(HMap *hmap, HNode *node);
// Unlink and return the matching node, or nullptr. The caller frees it.
HNode *hm_delete(HMap *hmap, HNode *key, HNodeEq eq);
size_t hm_size(HMap *hmap);
// Free the table arrays. Nodes are not touched.
void hm_clear(HMap *hmap);

#define container_of(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))
