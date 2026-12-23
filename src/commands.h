#pragma once

#include <map>
#include <string>
#include <vector>

#include "buffer.h"

// The keyspace. A std::map stands in until chapter 8 brings a hash table.
struct Database {
    std::map<std::string, std::string> data;
};

// Run one command against db and append its response frame to out.
// Command names are case-insensitive, as in Redis. cmd may be modified:
// SET moves the value out of it instead of copying.
void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out);
