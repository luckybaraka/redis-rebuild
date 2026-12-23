#include "commands.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "protocol.h"
#include "serialize.h"
#include "thread_pool.h"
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
    size_t heap_idx = kNotInHeap;  // position in Database::ttl_heap, if any
};

static void entry_destroy(Entry *entry) {
    zset_clear(&entry->zset);
    delete entry;
}

// Sorted sets bigger than this are freed on the thread pool. Below it a
// handoff to another thread costs more than just freeing the nodes.
static const size_t kLargeZsetSize = 1000;

static void zset_free_job(void *arg) {
    ZSet *zset = (ZSet *)arg;
    zset_clear(zset);
    delete zset;
}

// Empty a sorted set. A large one is moved into its own allocation and
// handed to a worker, so the event loop does not spend O(n) freeing it.
// ZSet holds only pointers to its nodes, so a plain copy takes them over.
static void release_zset(Database &db, ZSet &zset) {
    if (db.pool && hm_size(&zset.hmap) > kLargeZsetSize) {
        ZSet *detached = new ZSet(zset);
        zset = ZSet{};
        thread_pool_queue(db.pool, zset_free_job, detached);
    } else {
        zset_clear(&zset);
    }
}

static void entry_set_expiry(Database &db, Entry *entry, uint64_t expire_at_ms) {
    heap_upsert(db.ttl_heap, entry->heap_idx, HeapItem{expire_at_ms, &entry->heap_idx});
}

static void entry_clear_ttl(Database &db, Entry *entry) {
    if (entry->heap_idx != kNotInHeap) {
        heap_delete(db.ttl_heap, entry->heap_idx);
    }
}

static bool entry_expired(const Database &db, const Entry *entry, uint64_t now_ms) {
    return entry->heap_idx != kNotInHeap && db.ttl_heap[entry->heap_idx].val <= now_ms;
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

static void remove_entry(Database &db, Entry *entry) {
    entry_clear_ttl(db, entry);
    hm_delete(&db.keys, &entry->node, entry_eq);
    release_zset(db, entry->zset);
    entry_destroy(entry);
}

// Find a live key. A key whose TTL has passed but that the event loop has
// not deleted yet is deleted here instead (lazy expiry), so it is never
// returned.
static Entry *lookup(Database &db, Entry &probe) {
    HNode *node = hm_lookup(&db.keys, &probe.node, entry_eq);
    if (!node) {
        return nullptr;
    }
    Entry *entry = container_of(node, Entry, node);
    if (entry_expired(db, entry, db.clock())) {
        remove_entry(db, entry);
        return nullptr;
    }
    return entry;
}

static bool free_entry(HNode *node, void *) {
    entry_destroy(container_of(node, Entry, node));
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
    } else {
        // Like Redis, SET replaces a value of any type and drops its TTL.
        if (entry->type != T_STR) {
            release_zset(db, entry->zset);
            entry->type = T_STR;
        }
        entry_clear_ttl(db, entry);
    }
    entry->value.swap(cmd[2]);
    out_nil(out);
}

static void do_del(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (entry) {
        remove_entry(db, entry);
    }
    out_int(out, entry ? 1 : 0);  // number of keys removed
}

struct KeysWalk {
    Database *db;
    Buffer *out;
    uint64_t now_ms;
    uint32_t count;
};

static bool append_key(HNode *node, void *arg) {
    KeysWalk *walk = (KeysWalk *)arg;
    Entry *entry = container_of(node, Entry, node);
    if (!entry_expired(*walk->db, entry, walk->now_ms)) {
        out_str(*walk->out, entry->key);
        walk->count++;
    }
    return true;
}

// Every key, in no particular order. Like Redis KEYS * this walks the
// whole keyspace in one go, so it is for debugging, not for production
// traffic on a big database.
static void do_keys(Database &db, std::vector<std::string> &, Buffer &out) {
    // Expired keys awaiting deletion are skipped, so the count is only
    // known at the end.
    size_t pos = out_begin_arr(out);
    KeysWalk walk = {&db, &out, db.clock(), 0};
    hm_foreach(&db.keys, append_key, &walk);
    out_end_arr(out, pos, walk.count);
}

// DBSIZE: number of keys. Like Redis, this is the size of the table, so
// it still counts expired keys that have not been cleaned up yet.
static void do_dbsize(Database &db, std::vector<std::string> &, Buffer &out) {
    out_int(out, (int64_t)hm_size(&db.keys));
}

// Expiry commands. TTLs are in milliseconds, like PEXPIRE and PTTL in
// Redis.

// PEXPIRE key ms: 1 if the key exists, 0 if not. A TTL of zero or less
// deletes the key right away, as in Redis.
static void do_pexpire(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    int64_t ttl_ms = 0;
    if (!parse_int(cmd[2], ttl_ms)) {
        out_err(out, ERR_BAD_ARG, "ttl must be an integer");
        return;
    }
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (!entry) {
        out_int(out, 0);
        return;
    }
    if (ttl_ms <= 0) {
        remove_entry(db, entry);
    } else {
        uint64_t now = db.clock();
        uint64_t expire_at = (uint64_t)ttl_ms > UINT64_MAX - now ? UINT64_MAX : now + (uint64_t)ttl_ms;
        entry_set_expiry(db, entry, expire_at);
    }
    out_int(out, 1);
}

// PTTL key: milliseconds left, -1 if the key has no TTL, -2 if there is no
// such key. Same codes as Redis.
static void do_pttl(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (!entry) {
        out_int(out, -2);
    } else if (entry->heap_idx == kNotInHeap) {
        out_int(out, -1);
    } else {
        uint64_t left = db.ttl_heap[entry->heap_idx].val - db.clock();
        out_int(out, left > INT64_MAX ? INT64_MAX : (int64_t)left);
    }
}

// PERSIST key: 1 if a TTL was removed, 0 if the key had none or is missing.
static void do_persist(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    bool had_ttl = entry && entry->heap_idx != kNotInHeap;
    if (had_ttl) {
        entry_clear_ttl(db, entry);
    }
    out_int(out, had_ttl ? 1 : 0);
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
    {"dbsize", 1, do_dbsize},
    {"zadd", 4, do_zadd},
    {"zrem", 3, do_zrem},
    {"zscore", 3, do_zscore},
    {"zquery", 6, do_zquery},
    {"zrank", 3, do_zrank},
    {"pexpire", 3, do_pexpire},
    {"pttl", 2, do_pttl},
    {"persist", 2, do_persist},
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

int db_expiry_wait_ms(const Database &db, uint64_t now_ms) {
    if (db.ttl_heap.empty()) {
        return -1;
    }
    uint64_t due = db.ttl_heap[0].val;
    if (due <= now_ms) {
        return 0;
    }
    uint64_t wait = due - now_ms;
    return wait > INT_MAX ? INT_MAX : (int)wait;
}

size_t db_expire_keys(Database &db, uint64_t now_ms, size_t max_keys) {
    size_t deleted = 0;
    while (deleted < max_keys && !db.ttl_heap.empty() && db.ttl_heap[0].val <= now_ms) {
        Entry *entry = container_of(db.ttl_heap[0].ref, Entry, heap_idx);
        remove_entry(db, entry);
        deleted++;
    }
    return deleted;
}
