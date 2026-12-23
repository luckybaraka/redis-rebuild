#pragma once

#include <stddef.h>
#include <stdint.h>

#include <vector>

// Binary min-heap in a flat array: item i has children 2i+1 and 2i+2, and
// the smallest val is always at index 0.
//
// Each item points back at a size_t owned by the caller (ref). Whenever an
// item moves, the heap writes its new index there, so the owner can find
// and update or delete its item in O(log n) without searching.
struct HeapItem {
    uint64_t val = 0;
    size_t *ref = nullptr;
};

const size_t kNotInHeap = (size_t)-1;

// Insert item, or replace the item at pos if pos is inside the heap.
void heap_upsert(std::vector<HeapItem> &heap, size_t pos, HeapItem item);
// Remove the item at pos. Its owner's ref is set to kNotInHeap.
void heap_delete(std::vector<HeapItem> &heap, size_t pos);
