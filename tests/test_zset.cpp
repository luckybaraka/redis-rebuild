#include <stdlib.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "zset.h"

static bool add(ZSet &z, const std::string &name, double score) {
    return zset_insert(&z, name.data(), name.size(), score);
}

static ZNode *find(ZSet &z, const std::string &name) {
    return zset_lookup(&z, name.data(), name.size());
}

// All members in sorted order, read by walking offsets from the first.
static std::vector<std::pair<double, std::string>> walk(ZSet &z) {
    std::vector<std::pair<double, std::string>> out;
    ZNode *node = zset_seekge(&z, -1e308, "", 0);
    for (; node; node = znode_offset(node, 1)) {
        out.push_back({node->score, node->name});
    }
    return out;
}

static void test_insert_and_lookup() {
    ZSet z;
    CHECK(find(z, "a") == nullptr);
    CHECK(add(z, "a", 1.5));
    CHECK(add(z, "b", -2));
    ZNode *a = find(z, "a");
    CHECK(a && a->score == 1.5);
    CHECK(find(z, "c") == nullptr);
    CHECK_EQ(hm_size(&z.hmap), 2u);
    zset_clear(&z);
}

// Adding an existing name moves it instead of making a second copy.
static void test_update_moves_member() {
    ZSet z;
    add(z, "a", 1);
    add(z, "b", 2);
    add(z, "c", 3);
    CHECK(!add(z, "a", 10));
    CHECK(find(z, "a")->score == 10);
    CHECK_EQ(hm_size(&z.hmap), 3u);
    auto order = walk(z);
    CHECK(order.size() == 3 && order.back().second == "a");
    CHECK(!add(z, "a", 10));  // same score is a no-op
    zset_clear(&z);
}

// Equal scores order by name, bytewise, shorter first on a shared prefix.
static void test_ties_order_by_name() {
    ZSet z;
    for (const char *name : {"b", "ab", "a", "abc", ""}) {
        add(z, name, 5);
    }
    std::vector<std::string> names;
    for (auto &member : walk(z)) {
        names.push_back(member.second);
    }
    CHECK(names == (std::vector<std::string>{"", "a", "ab", "abc", "b"}));
    zset_clear(&z);
}

static void test_delete() {
    ZSet z;
    add(z, "a", 1);
    add(z, "b", 2);
    zset_delete(&z, find(z, "a"));
    CHECK(find(z, "a") == nullptr);
    CHECK(find(z, "b") != nullptr);
    CHECK_EQ(walk(z).size(), 1u);
    zset_delete(&z, find(z, "b"));
    CHECK(z.root == nullptr);
    zset_clear(&z);
}

static void test_seekge() {
    ZSet z;
    add(z, "a", 1);
    add(z, "b", 2);
    add(z, "c", 2);
    add(z, "d", 3);
    CHECK(zset_seekge(&z, 2, "", 0)->name == "b");      // first at score 2
    CHECK(zset_seekge(&z, 2, "b", 1)->name == "b");     // exact match
    CHECK(zset_seekge(&z, 2, "bb", 2)->name == "c");    // between two names
    CHECK(zset_seekge(&z, 2.5, "", 0)->name == "d");    // between scores
    CHECK(zset_seekge(&z, -100, "", 0)->name == "a");   // before everything
    CHECK(zset_seekge(&z, 3, "e", 1) == nullptr);       // past the end
    zset_clear(&z);
}

static void test_offset_range() {
    ZSet z;
    for (int i = 0; i < 10; i++) {
        add(z, "m" + std::to_string(i), i);
    }
    ZNode *start = zset_seekge(&z, 3, "", 0);
    CHECK(znode_offset(start, 0) == start);
    CHECK(znode_offset(start, 4)->name == "m7");
    CHECK(znode_offset(start, -3)->name == "m0");
    CHECK(znode_offset(start, -4) == nullptr);
    CHECK(znode_offset(start, 7) == nullptr);
    CHECK(znode_offset(nullptr, 1) == nullptr);
    zset_clear(&z);
}

// Random adds, updates and deletes checked against a std::set of
// (score, name) plus a name -> score map.
static void test_matches_reference_model() {
    ZSet z;
    std::set<std::pair<double, std::string>> order;
    std::map<std::string, double> scores;
    srand(13);
    bool ok = true;
    for (int step = 0; step < 20000 && ok; step++) {
        std::string name = "n" + std::to_string(rand() % 500);
        double score = (double)(rand() % 100) / 4;
        if (rand() % 3) {
            auto it = scores.find(name);
            bool fresh = it == scores.end();
            if (!fresh) {
                order.erase({it->second, name});
            }
            order.insert({score, name});
            scores[name] = score;
            ok = add(z, name, score) == fresh;
        } else if (ZNode *node = find(z, name)) {
            ok = scores.count(name) == 1;
            order.erase({scores[name], name});
            scores.erase(name);
            zset_delete(&z, node);
        } else {
            ok = scores.count(name) == 0;
        }
    }
    CHECK(ok);
    std::vector<std::pair<double, std::string>> want(order.begin(), order.end());
    CHECK(walk(z) == want);
    CHECK_EQ(hm_size(&z.hmap), scores.size());
    zset_clear(&z);  // ASan checks every node is freed
}

int main() {
    RUN(test_insert_and_lookup);
    RUN(test_update_moves_member);
    RUN(test_ties_order_by_name);
    RUN(test_delete);
    RUN(test_seekge);
    RUN(test_offset_range);
    RUN(test_matches_reference_model);
    return check_summary();
}
