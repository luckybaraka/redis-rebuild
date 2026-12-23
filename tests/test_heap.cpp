#include <stdlib.h>

#include <set>
#include <vector>

#include "check.h"
#include "heap.h"

// An owner of a heap item, like a key with a TTL.
struct Timer {
    uint64_t when = 0;
    size_t heap_idx = kNotInHeap;
};

// Heap order holds everywhere and every owner's index points at its item.
static bool heap_valid(const std::vector<HeapItem> &heap) {
    for (size_t i = 0; i < heap.size(); i++) {
        size_t left = 2 * i + 1, right = 2 * i + 2;
        if (left < heap.size() && heap[left].val < heap[i].val) {
            return false;
        }
        if (right < heap.size() && heap[right].val < heap[i].val) {
            return false;
        }
        if (*heap[i].ref != i) {
            return false;
        }
    }
    return true;
}

static void set_timer(std::vector<HeapItem> &heap, Timer &t, uint64_t when) {
    t.when = when;
    heap_upsert(heap, t.heap_idx, HeapItem{when, &t.heap_idx});
}

static void test_min_at_top() {
    std::vector<HeapItem> heap;
    Timer t[5];
    uint64_t whens[] = {50, 10, 40, 30, 20};
    for (int i = 0; i < 5; i++) {
        set_timer(heap, t[i], whens[i]);
    }
    CHECK(heap_valid(heap));
    CHECK_EQ(heap[0].val, 10u);
    CHECK(heap[0].ref == &t[1].heap_idx);
}

// Changing an existing item's value moves it, without adding a second one.
static void test_update_in_place() {
    std::vector<HeapItem> heap;
    Timer t[4];
    for (int i = 0; i < 4; i++) {
        set_timer(heap, t[i], 100 + i);
    }
    set_timer(heap, t[3], 1);  // now the earliest
    CHECK_EQ(heap.size(), 4u);
    CHECK(heap[0].ref == &t[3].heap_idx);
    set_timer(heap, t[3], 999);  // now the latest
    CHECK_EQ(heap.size(), 4u);
    CHECK(heap[0].ref == &t[0].heap_idx);
    CHECK(heap_valid(heap));
}

static void test_delete_marks_owner() {
    std::vector<HeapItem> heap;
    Timer a, b;
    set_timer(heap, a, 1);
    set_timer(heap, b, 2);
    heap_delete(heap, a.heap_idx);
    CHECK_EQ(a.heap_idx, kNotInHeap);
    CHECK_EQ(b.heap_idx, 0u);
    heap_delete(heap, b.heap_idx);
    CHECK(heap.empty());
}

// Random inserts, updates and deletes against a multiset of values, with
// the whole heap checked after every step.
static void test_matches_reference_model() {
    std::vector<HeapItem> heap;
    std::vector<Timer> timers(300);  // fixed size: refs must stay valid
    std::multiset<uint64_t> model;
    srand(15);
    bool ok = true;
    for (int step = 0; step < 20000 && ok; step++) {
        Timer &t = timers[(size_t)rand() % timers.size()];
        bool present = t.heap_idx != kNotInHeap;
        if (rand() % 3 == 0 && present) {
            model.erase(model.find(t.when));
            heap_delete(heap, t.heap_idx);
        } else {
            if (present) {
                model.erase(model.find(t.when));
            }
            uint64_t when = (uint64_t)rand() % 1000;
            set_timer(heap, t, when);
            model.insert(when);
        }
        ok = heap_valid(heap) && heap.size() == model.size() &&
             (heap.empty() || heap[0].val == *model.begin());
    }
    CHECK(ok);
}

// Popping the top repeatedly yields values in sorted order (heap sort).
static void test_pops_in_order() {
    std::vector<HeapItem> heap;
    std::vector<Timer> timers(1000);
    srand(16);
    for (Timer &t : timers) {
        set_timer(heap, t, (uint64_t)rand() % 100000);
    }
    uint64_t prev = 0;
    bool sorted = true;
    while (!heap.empty()) {
        sorted = sorted && heap[0].val >= prev;
        prev = heap[0].val;
        heap_delete(heap, 0);
    }
    CHECK(sorted);
}

int main() {
    RUN(test_min_at_top);
    RUN(test_update_in_place);
    RUN(test_delete_marks_owner);
    RUN(test_matches_reference_model);
    RUN(test_pops_in_order);
    return check_summary();
}
