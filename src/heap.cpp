#include "heap.h"

static size_t heap_parent(size_t i) {
    return (i + 1) / 2 - 1;
}

static size_t heap_left(size_t i) {
    return i * 2 + 1;
}

// Move the item at pos toward the root while it is smaller than its
// parent. Each item that moves has its owner's index updated.
static void heap_up(HeapItem *a, size_t pos) {
    HeapItem item = a[pos];
    while (pos > 0 && a[heap_parent(pos)].val > item.val) {
        a[pos] = a[heap_parent(pos)];
        *a[pos].ref = pos;
        pos = heap_parent(pos);
    }
    a[pos] = item;
    *a[pos].ref = pos;
}

// Move the item at pos toward the leaves while a child is smaller.
static void heap_down(HeapItem *a, size_t pos, size_t len) {
    HeapItem item = a[pos];
    while (true) {
        size_t left = heap_left(pos);
        size_t right = left + 1;
        size_t smallest = pos;
        uint64_t smallest_val = item.val;
        if (left < len && a[left].val < smallest_val) {
            smallest = left;
            smallest_val = a[left].val;
        }
        if (right < len && a[right].val < smallest_val) {
            smallest = right;
        }
        if (smallest == pos) {
            break;
        }
        a[pos] = a[smallest];
        *a[pos].ref = pos;
        pos = smallest;
    }
    a[pos] = item;
    *a[pos].ref = pos;
}

// An item whose value changed only ever needs to move one way.
static void heap_update(HeapItem *a, size_t pos, size_t len) {
    if (pos > 0 && a[heap_parent(pos)].val > a[pos].val) {
        heap_up(a, pos);
    } else {
        heap_down(a, pos, len);
    }
}

void heap_upsert(std::vector<HeapItem> &heap, size_t pos, HeapItem item) {
    if (pos < heap.size()) {
        heap[pos] = item;
    } else {
        pos = heap.size();
        heap.push_back(item);
    }
    heap_update(heap.data(), pos, heap.size());
}

// Fill the hole with the last item instead of shifting everything, then
// let that item sink or rise into place.
void heap_delete(std::vector<HeapItem> &heap, size_t pos) {
    *heap[pos].ref = kNotInHeap;
    heap[pos] = heap.back();
    heap.pop_back();
    if (pos < heap.size()) {
        heap_update(heap.data(), pos, heap.size());
    }
}
