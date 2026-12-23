#include <set>
#include <stdlib.h>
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

// Random inserts and deletes checked against std::set.
static void test_matches_reference_model() {
    HMap m;
    std::set<int> model;
    srand(8);
    for (int step = 0; step < 20000; step++) {
        int key = rand() % 2000;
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
    for (int key = 0; key < 2000; key++) {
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

int main() {
    RUN(test_empty_map);
    RUN(test_insert_lookup_delete);
    RUN(test_collisions);
    RUN(test_matches_reference_model);
    return check_summary();
}
