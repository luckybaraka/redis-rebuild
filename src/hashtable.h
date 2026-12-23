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

// Two tables so resizing can happen a little at a time. Inserts go to
// newer. While older is non-empty, every operation also moves a few of
// its nodes across, so no single call pays for the whole resize.
struct HMap {
    HTab newer;
    HTab older;
    size_t migrate_pos = 0;  // next slot of older to move
};

// Average chain length that triggers a resize. Chaining copes with a few
// nodes per slot, so this can be well above 1.
const size_t kMaxLoadFactor = 8;
// Upper bound on slots visited per operation while resizing.
const size_t kRehashingWork = 128;

// eq compares the keys of two nodes. It is only called when hcodes match.
typedef bool (*HNodeEq)(HNode *, HNode *);

HNode *hm_lookup(HMap *hmap, HNode *key, HNodeEq eq);
void hm_insert(HMap *hmap, HNode *node);
// Unlink and return the matching node, or nullptr. The caller frees it.
HNode *hm_delete(HMap *hmap, HNode *key, HNodeEq eq);
size_t hm_size(HMap *hmap);
// Call f on every node until it returns false. f may free the node it is
// given, but must not insert or delete through the map.
void hm_foreach(HMap *hmap, bool (*f)(HNode *, void *), void *arg);
// Free the table arrays. Nodes are not touched.
void hm_clear(HMap *hmap);

// 64-bit FNV-1a. Fast and well spread for short keys like Redis keys.
// Not resistant to deliberate collision attacks (see the chapter 8 notes).
uint64_t str_hash(const uint8_t *data, size_t len);

#define container_of(ptr, type, member) \
    ((type *)((char *)(ptr) - offsetof(type, member)))
