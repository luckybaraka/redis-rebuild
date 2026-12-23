#pragma once

#include <string>
#include <vector>

#include "buffer.h"
#include "hashtable.h"

// The keyspace: a progressively resized hash table of Entry nodes.
// Owns its entries and frees them on destruction.
struct Database {
    HMap keys;

    Database() = default;
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;
    ~Database();
};

// Run one command against db and append its response frame to out.
// Command names are case-insensitive, as in Redis. cmd may be modified:
// SET moves the value out of it instead of copying.
void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out);
