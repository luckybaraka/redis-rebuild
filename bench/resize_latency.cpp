// Worst-case insert latency: progressive HMap vs std::unordered_map.
//
// Both tables get the same keys. Each insert is timed on its own. The
// number that matters is the max: the slowest single insert is what a
// client stuck behind a resize would feel.
//
// The averages are not comparable. HMap entries are allocated before the
// timer starts, while unordered_map allocates its node inside emplace.
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include "hashtable.h"

struct Entry {
    HNode node;
    std::string key;
    std::string value;
};

static uint64_t now_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void report(const char *name, std::vector<uint64_t> &samples) {
    std::sort(samples.begin(), samples.end());
    uint64_t total = 0;
    for (uint64_t s : samples) {
        total += s;
    }
    size_t n = samples.size();
    printf("%-20s avg %6.0f ns   p99.9 %8.1f us   max %8.1f ms\n", name,
           (double)total / (double)n, (double)samples[n * 999 / 1000] / 1e3,
           (double)samples[n - 1] / 1e6);
}

int main(int argc, char **argv) {
    size_t n = argc > 1 ? (size_t)atol(argv[1]) : 2000000;
    std::vector<std::string> keys;
    keys.reserve(n);
    for (size_t i = 0; i < n; i++) {
        keys.push_back("key:" + std::to_string(i));
    }
    std::vector<uint64_t> samples(n);

    {
        HMap map;
        std::vector<Entry *> entries;
        entries.reserve(n);
        for (size_t i = 0; i < n; i++) {
            Entry *e = new Entry();
            e->key = keys[i];
            e->value = "v";
            e->node.hcode = str_hash((const uint8_t *)e->key.data(), e->key.size());
            entries.push_back(e);
        }
        for (size_t i = 0; i < n; i++) {
            uint64_t t0 = now_ns();
            hm_insert(&map, &entries[i]->node);
            samples[i] = now_ns() - t0;
        }
        report("progressive HMap", samples);
        hm_clear(&map);
        for (Entry *e : entries) {
            delete e;
        }
    }

    {
        std::unordered_map<std::string, std::string> map;
        for (size_t i = 0; i < n; i++) {
            uint64_t t0 = now_ns();
            map.emplace(keys[i], "v");
            samples[i] = now_ns() - t0;
        }
        report("std::unordered_map", samples);
    }
    printf("(%zu inserts each)\n", n);
    return 0;
}
