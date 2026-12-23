#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <set>
#include <vector>

#include "check.h"
#include "hashtable.h"

// A test payload: an int key with the node embedded, the way real
// callers use the table.
struct Item {
    HNode node;
    int key = 0;
};

static uint64_t hash_int(int k) {
    uint64_t h = (uint64_t)k * 0x9E3779B97F4A7C15ull;  // spread bits around
    return h ^ (h >> 32);
}

static bool item_eq(HNode *a, HNode *b) {
    return container_of(a, Item, node)->key == container_of(b, Item, node)->key;
}

static Item *make_item(int key) {
    Item *it = new Item();
    it->key = key;
    it->node.hcode = hash_int(key);
    return it;
}

static Item *find(HMap *m, int key) {
    Item probe;
    probe.key = key;
    probe.node.hcode = hash_int(key);
    HNode *n = hm_lookup(m, &probe.node, item_eq);
    return n ? container_of(n, Item, node) : nullptr;
}

static Item *remove(HMap *m, int key) {
    Item probe;
    probe.key = key;
    probe.node.hcode = hash_int(key);
    HNode *n = hm_delete(m, &probe.node, item_eq);
    return n ? container_of(n, Item, node) : nullptr;
}

static void test_empty_map() {
    HMap m;
    CHECK(find(&m, 1) == nullptr);
    CHECK(remove(&m, 1) == nullptr);
    CHECK_EQ(hm_size(&m), 0u);
    hm_clear(&m);
}

static void test_insert_lookup_delete() {
    HMap m;
    Item *a = make_item(10);
    hm_insert(&m, &a->node);
    CHECK(find(&m, 10) == a);
    CHECK(find(&m, 11) == nullptr);
    CHECK_EQ(hm_size(&m), 1u);

    CHECK(remove(&m, 10) == a);
    CHECK(find(&m, 10) == nullptr);
    CHECK_EQ(hm_size(&m), 0u);
    delete a;
    hm_clear(&m);
}

// Every node lands in the same chain. Deleting from the front, middle and
// end of a chain all go through the same pointer-to-pointer path.
static void test_collisions() {
    HMap m;
    std::vector<Item *> items;
    for (int k = 0; k < 5; k++) {
        Item *it = make_item(k);
        it->node.hcode = 42;  // force one chain
        items.push_back(it);
        hm_insert(&m, &it->node);
    }
    auto lookup42 = [&](int key) -> Item * {
        Item probe;
        probe.key = key;
        probe.node.hcode = 42;
        HNode *n = hm_lookup(&m, &probe.node, item_eq);
        return n ? container_of(n, Item, node) : nullptr;
    };
    auto remove42 = [&](int key) -> Item * {
        Item probe;
        probe.key = key;
        probe.node.hcode = 42;
        HNode *n = hm_delete(&m, &probe.node, item_eq);
        return n ? container_of(n, Item, node) : nullptr;
    };
    for (int k = 0; k < 5; k++) {
        CHECK(lookup42(k) == items[k]);
    }
    CHECK(remove42(4) == items[4]);  // front of the chain (pushed last)
    CHECK(remove42(2) == items[2]);  // middle
    CHECK(remove42(0) == items[0]);  // end
    CHECK(lookup42(1) == items[1]);
    CHECK(lookup42(3) == items[3]);
    CHECK(lookup42(2) == nullptr);
    CHECK_EQ(hm_size(&m), 2u);
    for (Item *it : items) {
        delete it;
    }
    hm_clear(&m);
}

// Random inserts and deletes checked against std::set. Big enough to go
// through several resizes.
static void test_matches_reference_model() {
    HMap m;
    std::set<int> model;
    srand(8);
    for (int step = 0; step < 200000; step++) {
        int key = rand() % 20000;
        if (rand() % 2) {
            if (!find(&m, key)) {
                hm_insert(&m, &make_item(key)->node);
                model.insert(key);
            }
        } else if (Item *it = remove(&m, key)) {
            delete it;
            model.erase(key);
        }
    }
    CHECK_EQ(hm_size(&m), model.size());
    for (int key = 0; key < 20000; key++) {
        bool present = find(&m, key) != nullptr;
        if (present != (model.count(key) == 1)) {
            CHECK(present == (model.count(key) == 1));
            break;
        }
    }
    for (int key : model) {
        delete remove(&m, key);
    }
    CHECK_EQ(hm_size(&m), 0u);
    hm_clear(&m);
}

// Filling past the load factor starts a resize, and the old table drains
// as later operations run.
static void test_grows_progressively() {
    HMap m;
    std::vector<Item *> items;
    int k = 0;
    while (!m.older.tab) {
        Item *it = make_item(k++);
        items.push_back(it);
        hm_insert(&m, &it->node);
    }
    size_t slots_before = m.older.mask + 1;
    CHECK_EQ(m.newer.mask + 1, slots_before * 2);
    CHECK_EQ(hm_size(&m), items.size());

    // Every key stays reachable while nodes are split across two tables.
    for (Item *it : items) {
        CHECK(find(&m, it->key) == it);
    }
    CHECK(m.older.tab == nullptr);  // those lookups finished the move
    CHECK_EQ(m.newer.size, items.size());

    for (Item *it : items) {
        delete remove(&m, it->key);
    }
    hm_clear(&m);
}

// The point of progressive resizing: no single call moves more than
// kRehashingWork nodes, however big the table is.
static void test_resize_work_is_bounded() {
    HMap m;
    std::vector<Item *> items;
    int k = 0;
    // Grow until a resize starts with a large old table.
    while (!(m.older.tab && m.older.size > 10 * kRehashingWork)) {
        Item *it = make_item(k++);
        items.push_back(it);
        hm_insert(&m, &it->node);
    }
    while (m.older.tab) {
        size_t before = m.older.size;
        find(&m, -1);
        size_t moved = before - m.older.size;
        if (moved > kRehashingWork) {
            CHECK(moved <= kRehashingWork);
            break;
        }
    }
    CHECK(m.older.tab == nullptr);
    CHECK_EQ(hm_size(&m), items.size());
    for (Item *it : items) {
        delete it;
    }
    hm_clear(&m);
}

// Deleting keys that still live in the old table during a resize.
static void test_delete_during_resize() {
    HMap m;
    std::vector<Item *> items;
    int k = 0;
    while (!(m.older.tab && m.older.size > 2 * kRehashingWork)) {
        Item *it = make_item(k++);
        items.push_back(it);
        hm_insert(&m, &it->node);
    }
    for (Item *it : items) {
        CHECK(remove(&m, it->key) == it);
        delete it;
    }
    CHECK_EQ(hm_size(&m), 0u);
    hm_clear(&m);
}

static uint64_t hash_str(const char *s) {
    return str_hash((const uint8_t *)s, strlen(s));
}

// Reference values from the FNV spec's test suite.
static void test_str_hash_known_values() {
    CHECK_EQ(hash_str(""), 0xcbf29ce484222325ull);
    CHECK_EQ(hash_str("a"), 0xaf63dc4c8601ec8cull);
    CHECK_EQ(hash_str("foobar"), 0x85944171f73967e8ull);
}

// Keys that differ by one character should land in different slots of a
// small table most of the time.
static void test_str_hash_spreads_similar_keys() {
    const size_t slots = 64;
    std::set<uint64_t> used;
    char key[32];
    for (int i = 0; i < 64; i++) {
        snprintf(key, sizeof(key), "user:%d", i);
        used.insert(hash_str(key) & (slots - 1));
    }
    CHECK(used.size() > 32);  // a uniform hash fills about 40 of 64
}

static bool collect_key(HNode *node, void *arg) {
    ((std::set<int> *)arg)->insert(container_of(node, Item, node)->key);
    return true;
}

static bool free_item(HNode *node, void *) {
    delete container_of(node, Item, node);
    return true;
}

// foreach has to cover both tables while a resize is in progress, and
// must allow the callback to free the node (used for teardown).
static void test_foreach_visits_everything() {
    HMap m;
    std::set<int> want;
    int k = 0;
    while (!(m.older.tab && m.older.size > kRehashingWork)) {
        hm_insert(&m, &make_item(k)->node);
        want.insert(k++);
    }
    std::set<int> seen;
    hm_foreach(&m, collect_key, &seen);
    CHECK(seen == want);

    hm_foreach(&m, free_item, nullptr);  // ASan reports any leak or double free
    hm_clear(&m);
}

static bool stop_after_three(HNode *, void *arg) {
    return ++*(int *)arg < 3;
}

static void test_foreach_stops_early() {
    HMap m;
    std::vector<Item *> items;
    for (int k = 0; k < 10; k++) {
        items.push_back(make_item(k));
        hm_insert(&m, &items.back()->node);
    }
    int calls = 0;
    hm_foreach(&m, stop_after_three, &calls);
    CHECK_EQ(calls, 3);
    for (Item *it : items) {
        delete it;
    }
    hm_clear(&m);
}

int main() {
    RUN(test_empty_map);
    RUN(test_insert_lookup_delete);
    RUN(test_collisions);
    RUN(test_matches_reference_model);
    RUN(test_grows_progressively);
    RUN(test_resize_work_is_bounded);
    RUN(test_delete_during_resize);
    RUN(test_foreach_visits_everything);
    RUN(test_foreach_stops_early);
    RUN(test_str_hash_known_values);
    RUN(test_str_hash_spreads_similar_keys);
    return check_summary();
}
