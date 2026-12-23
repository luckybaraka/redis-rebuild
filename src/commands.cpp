#include "commands.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "protocol.h"
#include "serialize.h"
#include "zset.h"

enum : uint32_t {
    T_STR = 0,
    T_ZSET = 1,
};

// One key and its value, with the hash table node embedded in it. Holds
// either a string or a sorted set, as type says. Both members exist
// rather than sharing a union; it costs a few bytes per key and keeps
// construction and teardown plain.
struct Entry {
    HNode node;
    std::string key;
    uint32_t type = T_STR;
    std::string value;
    ZSet zset;
};

static void entry_free(Entry *entry) {
    zset_clear(&entry->zset);
    delete entry;
}

static bool entry_eq(HNode *a, HNode *b) {
    return container_of(a, Entry, node)->key == container_of(b, Entry, node)->key;
}

// Build a lookup probe by taking the key out of the command, which saves
// copying it.
static void make_probe(Entry &probe, std::string &key) {
    probe.key.swap(key);
    probe.node.hcode = str_hash((const uint8_t *)probe.key.data(), probe.key.size());
}

static Entry *lookup(Database &db, Entry &probe) {
    HNode *node = hm_lookup(&db.keys, &probe.node, entry_eq);
    return node ? container_of(node, Entry, node) : nullptr;
}

static bool free_entry(HNode *node, void *) {
    entry_free(container_of(node, Entry, node));
    return true;
}

// Insert a new entry for the key held by probe, taking the key from it.
static Entry *add_entry(Database &db, Entry &probe, uint32_t type) {
    Entry *entry = new Entry();
    entry->node.hcode = probe.node.hcode;
    entry->key.swap(probe.key);
    entry->type = type;
    hm_insert(&db.keys, &entry->node);
    return entry;
}

static void remove_entry(Database &db, Entry *entry) {
    hm_delete(&db.keys, &entry->node, entry_eq);
    entry_free(entry);
}

// The whole string must be a number. strtod and strtoll stop at the
// first bad character, so check they reached the end.
static bool parse_double(const std::string &s, double &out) {
    char *end = nullptr;
    out = strtod(s.c_str(), &end);
    return !s.empty() && end == s.c_str() + s.size() && !isnan(out);
}

static bool parse_int(const std::string &s, int64_t &out) {
    char *end = nullptr;
    errno = 0;
    out = strtoll(s.c_str(), &end, 10);
    return !s.empty() && end == s.c_str() + s.size() && errno == 0;
}

static void type_error(Buffer &out) {
    out_err(out, ERR_BAD_TYP, "key holds the wrong kind of value");
}

Database::~Database() {
    hm_foreach(&keys, free_entry, nullptr);
    hm_clear(&keys);
}

static void do_get(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (!entry) {
        out_nil(out);
        return;
    }
    if (entry->type != T_STR) {
        type_error(out);
        return;
    }
    out_str(out, entry->value);  // copied once, straight into out
}

static void do_set(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (!entry) {
        entry = add_entry(db, probe, T_STR);
    } else if (entry->type != T_STR) {
        // Like Redis, SET replaces a value of any type.
        zset_clear(&entry->zset);
        entry->type = T_STR;
    }
    entry->value.swap(cmd[2]);
    out_nil(out);
}

static void do_del(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    HNode *node = hm_delete(&db.keys, &probe.node, entry_eq);
    if (node) {
        entry_free(container_of(node, Entry, node));
    }
    out_int(out, node ? 1 : 0);  // number of keys removed
}

static bool append_key(HNode *node, void *arg) {
    out_str(*(Buffer *)arg, container_of(node, Entry, node)->key);
    return true;
}

// Every key, in no particular order. Like Redis KEYS * this walks the
// whole keyspace in one go, so it is for debugging, not for production
// traffic on a big database.
static void do_keys(Database &db, std::vector<std::string> &, Buffer &out) {
    out_arr(out, (uint32_t)hm_size(&db.keys));
    hm_foreach(&db.keys, append_key, &out);
}

// Sorted set commands.

// Find the sorted set stored at the key in probe. A missing key reads as
// an empty set, so *entry is set to nullptr. Returns false (and writes a type
// error) if the key holds something else.
static bool find_zset(Database &db, Entry &probe, Entry **entry, Buffer &out) {
    *entry = lookup(db, probe);
    if (*entry && (*entry)->type != T_ZSET) {
        type_error(out);
        return false;
    }
    return true;
}

// ZADD key score name: 1 if name was added, 0 if only its score changed.
static void do_zadd(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    double score = 0;
    if (!parse_double(cmd[2], score)) {
        out_err(out, ERR_BAD_ARG, "score is not a valid number");
        return;
    }
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = nullptr;
    if (!find_zset(db, probe, &entry, out)) {
        return;
    }
    if (!entry) {
        entry = add_entry(db, probe, T_ZSET);
    }
    const std::string &name = cmd[3];
    out_int(out, zset_insert(&entry->zset, name.data(), name.size(), score) ? 1 : 0);
}

// ZREM key name: 1 if name was removed, 0 if it was not there. A set left
// empty is deleted, as in Redis.
static void do_zrem(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = nullptr;
    if (!find_zset(db, probe, &entry, out)) {
        return;
    }
    const std::string &name = cmd[2];
    ZNode *node = entry ? zset_lookup(&entry->zset, name.data(), name.size()) : nullptr;
    if (node) {
        zset_delete(&entry->zset, node);
        if (!entry->zset.root) {
            remove_entry(db, entry);
        }
    }
    out_int(out, node ? 1 : 0);
}

// ZSCORE key name: the score, or nil.
static void do_zscore(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = nullptr;
    if (!find_zset(db, probe, &entry, out)) {
        return;
    }
    const std::string &name = cmd[2];
    ZNode *node = entry ? zset_lookup(&entry->zset, name.data(), name.size()) : nullptr;
    if (node) {
        out_dbl(out, node->score);
    } else {
        out_nil(out);
    }
}

// ZRANK key name: zero-based position in score order, or nil. O(log n)
// thanks to the subtree counts in the AVL tree.
static void do_zrank(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = nullptr;
    if (!find_zset(db, probe, &entry, out)) {
        return;
    }
    const std::string &name = cmd[2];
    ZNode *node = entry ? zset_lookup(&entry->zset, name.data(), name.size()) : nullptr;
    if (node) {
        out_int(out, avl_rank(&node->tree));
    } else {
        out_nil(out);
    }
}

// ZQUERY key score name offset limit
//
// Members at or after (score, name) in sorted order, skipping offset of
// them (negative steps back), returning at most limit members. The reply
// is a flat array: name, score, name, score, ...
static void do_zquery(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    double score = 0;
    int64_t offset = 0;
    int64_t limit = 0;
    if (!parse_double(cmd[2], score)) {
        out_err(out, ERR_BAD_ARG, "score is not a valid number");
        return;
    }
    if (!parse_int(cmd[4], offset) || !parse_int(cmd[5], limit)) {
        out_err(out, ERR_BAD_ARG, "offset and limit must be integers");
        return;
    }
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = nullptr;
    if (!find_zset(db, probe, &entry, out)) {
        return;
    }

    size_t pos = out_begin_arr(out);
    int64_t count = 0;
    if (entry && limit > 0) {
        const std::string &name = cmd[3];
        ZNode *node = zset_seekge(&entry->zset, score, name.data(), name.size());
        for (node = znode_offset(node, offset); node && count < limit; count++) {
            out_str(out, node->name);
            out_dbl(out, node->score);
            node = znode_offset(node, 1);
        }
    }
    out_end_arr(out, pos, (uint32_t)(count * 2));
}

struct CommandSpec {
    const char *name;
    size_t argc;  // including the command name
    void (*run)(Database &, std::vector<std::string> &, Buffer &);
};

static const CommandSpec kCommands[] = {
    {"get", 2, do_get},
    {"set", 3, do_set},
    {"del", 2, do_del},
    {"keys", 1, do_keys},
    {"zadd", 4, do_zadd},
    {"zrem", 3, do_zrem},
    {"zscore", 3, do_zscore},
    {"zquery", 6, do_zquery},
    {"zrank", 3, do_zrank},
};

static void dispatch(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    if (cmd.empty()) {
        out_err(out, ERR_BAD_ARG, "empty command");
        return;
    }
    for (const CommandSpec &spec : kCommands) {
        if (strcasecmp(cmd[0].c_str(), spec.name) != 0) {
            continue;
        }
        if (cmd.size() != spec.argc) {
            out_err(out, ERR_BAD_ARG,
                    std::string("wrong number of arguments for '") + spec.name + "'");
            return;
        }
        spec.run(db, cmd, out);
        return;
    }
    out_err(out, ERR_UNKNOWN, "unknown command '" + cmd[0] + "'");
}

void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    size_t start = begin_response(out);
    dispatch(db, cmd, out);
    end_response(out, start);
}
