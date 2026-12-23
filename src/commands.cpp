#include "commands.h"

#include <strings.h>

#include "protocol.h"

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

static void reply(Buffer &out, uint32_t status, const std::string &data = "") {
    size_t start = begin_response(out, status);
    out.append((const uint8_t *)data.data(), data.size());
    end_response(out, start);
}

static void do_get(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    Entry *entry = lookup(db, probe);
    if (!entry) {
        reply(out, RES_NX);
        return;
    }
    reply(out, RES_OK, entry->value);  // copied once, straight into out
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
    reply(out, RES_OK);
}

static void do_del(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    Entry probe;
    make_probe(probe, cmd[1]);
    if (HNode *node = hm_delete(&db.keys, &probe.node, entry_eq)) {
        delete container_of(node, Entry, node);
    }
    reply(out, RES_OK);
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
};

void run_command(Database &db, std::vector<std::string> &cmd, Buffer &out) {
    if (cmd.empty()) {
        reply(out, RES_ERR, "empty command");
        return;
    }
    for (const CommandSpec &spec : kCommands) {
        if (strcasecmp(cmd[0].c_str(), spec.name) != 0) {
            continue;
        }
        if (cmd.size() != spec.argc) {
            reply(out, RES_ERR,
                  std::string("wrong number of arguments for '") + spec.name + "'");
            return;
        }
        spec.run(db, cmd, out);
        return;
    }
    reply(out, RES_ERR, "unknown command '" + cmd[0] + "'");
}
