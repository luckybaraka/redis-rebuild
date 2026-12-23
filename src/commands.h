#pragma once

#include <string>
#include <vector>

#include "buffer.h"
#include "clock.h"
#include "hashtable.h"
#include "heap.h"

struct ThreadPool;

// The keyspace: a progressively resized hash table of Entry nodes, plus a
// min-heap of expiry times for keys with a TTL. Owns its entries and frees
// them on destruction.
struct Database {
    HMap keys;
    std::vector<HeapItem> ttl_heap;      // soonest expiry first
    uint64_t (*clock)() = monotonic_ms;  // tests swap in a fake clock
    ThreadPool *pool = nullptr;          // if set, big values are freed on it

    Database() = default;
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;
    ~Database();
};

// Run one command against db and append its response frame to out.
// Command names are case-insensitive, as in Redis. cmd may be modified:
// SET moves the value out of it instead of copying.
void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out);

// Milliseconds until the next key expires: -1 if no key has a TTL, 0 if
// one is already due.
int db_expiry_wait_ms(const Database &db, uint64_t now_ms);

// Delete keys whose TTL has passed, at most max_keys of them so one call
// cannot stall the event loop. Returns how many were deleted.
size_t db_expire_keys(Database &db, uint64_t now_ms, size_t max_keys);
