#include "commands.h"

#include <strings.h>

#include "protocol.h"
#include "serialize.h"

// One key-value pair, with the hash table node embedded in it.
struct Entry {
    HNode node;
    std::string key;
    std::string value;
};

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
    delete container_of(node, Entry, node);
    return true;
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
    out_str(out, entry->value);  // copied once, straight into out
}

static void do_set(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    if (Entry *entry = lookup(db, probe)) {
        entry->value.swap(cmd[2]);
    } else {
        Entry *fresh = new Entry();
        fresh->node.hcode = probe.node.hcode;
        fresh->key.swap(probe.key);
        fresh->value.swap(cmd[2]);
        hm_insert(&db.keys, &fresh->node);
    }
    out_nil(out);
}

static void do_del(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    HNode *node = hm_delete(&db.keys, &probe.node, entry_eq);
    if (node) {
        delete container_of(node, Entry, node);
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
